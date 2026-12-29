#include "vm/typed/linked_lazy.h"

#include "metadata/user_string.h"
#include "vm/semantics/exceptions.h"
#include "vm/typed/bind_extension.h"

#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace novaclr::vm::typed {
namespace lazy_detail {

constexpr uint32_t rid_mask = 0xffffffu;

[[noreturn]] inline void fail_lazy(const char* reason) {
    throw metadata::ParseError{5, 0, reason};
}

inline void require(bool condition, const char* reason = "unsupported linked lazy body") {
    if (!condition) fail_lazy(reason);
}

inline const Method& core_method(const Module& core, uint32_t token, bool allow_internal = false) {
    const auto row = token & rid_mask;
    require((token >> 24) == 6u && row && row <= core.image.methods.size(), "invalid CoreLib lazy method token");
    const auto& m = core.image.methods[row - 1];
    require(m.token == token, "mismatched CoreLib lazy method token");
    if (!allow_internal) {
        require(m.rva && m.il_size && (!m.impl_flags || m.impl_flags == 0x8u || m.impl_flags == 0x100u),
                "unsupported CoreLib lazy method impl");
    }
    return m;
}

inline uint32_t find_core_type(const Module& core, std::string_view ns, std::string_view name) {
    const auto& t = core.tables;
    for (uint32_t rid = 1; rid <= t.count(2); ++rid) {
        if (t.string(t.get(2, rid, 1)) == name && t.string(t.get(2, rid, 2)) == ns)
            return 0x02000000u | rid;
    }
    return 0;
}

inline bool is_core_type(const Module& core, uint32_t token, std::string_view ns, std::string_view name) {
    const auto rid = token & rid_mask;
    if ((token >> 24) != 2u || !rid || rid > core.tables.count(2)) return false;
    return core.tables.string(core.tables.get(2, rid, 1)) == name &&
           core.tables.string(core.tables.get(2, rid, 2)) == ns;
}

inline std::vector<uint8_t> method_sig_bytes(const Module& mod, const Method& m) {
    return std::vector<uint8_t>(mod.image.bytes.begin() + m.signature_offset,
                                mod.image.bytes.begin() + m.signature_offset + m.signature_size);
}

inline uint32_t find_core_method(const Module& core, uint32_t owner, std::string_view name,
                                 const std::vector<uint8_t>& sig_bytes) {
    const auto& t = core.tables;
    const auto rid = owner & rid_mask;
    require((owner >> 24) == 2u && rid && rid <= t.count(2), "invalid CoreLib lazy owner");
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    uint32_t found = 0;
    for (auto i = t.get(2, rid, 5); i < end; ++i) {
        if (t.string(t.get(6, i, 3)) != name) continue;
        const auto blob = t.blob(t.get(6, i, 4));
        if (blob.size != sig_bytes.size() ||
            !std::equal(sig_bytes.begin(), sig_bytes.end(), core.image.bytes.data() + blob.offset))
            continue;
        require(!found, "ambiguous CoreLib lazy method");
        found = 0x06000000u | i;
    }
    require(found != 0, "missing CoreLib lazy method");
    return found;
}

inline uint32_t find_core_cctor(const Module& core, uint32_t owner) {
    return find_core_method(core, owner, ".cctor", {0x00, 0x00, 0x01});
}

inline bool verify_enum_constants(const Module& core, uint32_t token,
                                  const std::vector<std::pair<const char*, int32_t>>& expected) {
    const auto& t = core.tables;
    const auto rid = token & rid_mask;
    if ((token >> 24) != 2u || !rid || rid > t.count(2)) return false;
    const auto base = t.get(2, rid, 3);
    if ((base & 3u) != 0u || !(base >> 2) || !is_core_type(core, 0x02000000u | (base >> 2), "System", "Enum"))
        return false;
    const auto first = t.get(2, rid, 4);
    const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    if (!first || end != first + expected.size() + 1 || end > t.count(4) + 1) return false;
    if (t.get(4, first, 0) != 0x606u || t.string(t.get(4, first, 1)) != "value__") return false;
    if (!Shape(core, t.blob(t.get(4, first, 2))).end({6, 8})) return false;
    for (size_t i = 0; i < expected.size(); ++i) {
        const auto fid = first + static_cast<uint32_t>(i) + 1;
        if (t.get(4, fid, 0) != 0x8056u || t.string(t.get(4, fid, 1)) != expected[i].first)
            return false;
        Shape fsig(core, t.blob(t.get(4, fid, 2)));
        uint32_t ft = 0;
        if (!fsig.take({6, 0x11}) || !fsig.type_def(ft) || ft != token || !fsig.end()) return false;
        const auto parent = fid << 2;
        uint32_t lo = 1, hi = t.count(11) + 1;
        while (lo < hi) {
            const auto mid = lo + (hi - lo) / 2;
            if (t.get(11, mid, 1) < parent) lo = mid + 1;
            else hi = mid;
        }
        if (lo > t.count(11) || t.get(11, lo, 1) != parent || t.get(11, lo, 0) != 8u) return false;
        const auto val_blob = t.blob(t.get(11, lo, 2));
        if (val_blob.size != 4) return false;
        const int32_t actual = static_cast<int32_t>(
            static_cast<uint32_t>(core.image.bytes[val_blob.offset]) |
            (static_cast<uint32_t>(core.image.bytes[val_blob.offset + 1]) << 8) |
            (static_cast<uint32_t>(core.image.bytes[val_blob.offset + 2]) << 16) |
            (static_cast<uint32_t>(core.image.bytes[val_blob.offset + 3]) << 24));
        if (actual != expected[i].second) return false;
    }
    return true;
}

inline Type find_func_delegate(const Module& module, uint32_t payload_token) {
    const auto& tables = module.tables;
    const uint32_t target_tok = lazy_is_metadata(payload_token) ? 8u : payload_token;
    for (uint32_t row = 1; row <= tables.count(27); ++row) {
        Shape spec(module, tables.blob(tables.get(27, row, 0)));
        if (!spec.take({0x15u, 0x12u}) || !spec.runtime("Func`1") || !spec.take({1u})) continue;
        if (lazy_primitive_tag(target_tok)) {
            if (spec.end({static_cast<uint8_t>(target_tok)}))
                return {Kind::Delegate, 0x1b000000u | row};
        } else if ((target_tok >> 24) == 2u) {
            const bool vt = module.classes.at(target_tok).value_type;
            uint32_t td = 0;
            if (spec.take({vt ? uint8_t(0x11) : uint8_t(0x12)}) && spec.type_def(td) &&
                td == target_tok && spec.end()) {
                return {Kind::Delegate, 0x1b000000u | row};
            }
        }
    }
    // Literal null passed as Func<T> requires no Func<T> TypeSpec in metadata.
    return {Kind::Null};
}

inline std::string full_type_name(const Module& mod, uint32_t td) {
    const auto rid = td & rid_mask;
    const auto name = std::string(mod.tables.string(mod.tables.get(2, rid, 1)));
    const auto ns = std::string(mod.tables.string(mod.tables.get(2, rid, 2)));
    const auto it = mod.classes.find(td);
    if (it != mod.classes.end() && it->second.enclosing) {
        return full_type_name(mod, it->second.enclosing) + "+" + name;
    }
    return ns.empty() ? name : (ns + "." + name);
}

inline uint32_t find_public_parameterless_ctor(const Module& mod, uint32_t td) {
    const auto& t = mod.tables;
    const auto rid = td & rid_mask;
    if ((td >> 24) != 2u || !rid || rid > t.count(2)) return 0;
    const auto cls = mod.classes.find(td);
    if (cls == mod.classes.end() || cls->second.abstract || cls->second.value_type ||
        cls->second.generic || cls->second.is_interface || cls->second.delegate)
        return 0;
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    for (auto i = t.get(2, rid, 5); i < end; ++i) {
        if (t.string(t.get(6, i, 3)) != ".ctor") continue;
        const auto flags = t.get(6, i, 2);
        // Public (6) + SpecialName (0x800) + RTSpecialName (0x1000), non-static
        if ((flags & 0x0017u) != 0x0006u || (flags & 0x1800u) != 0x1800u) continue;
        if (!Shape(mod, t.blob(t.get(6, i, 4))).end({0x20, 0, 1})) continue;
        const auto& m = mod.image.methods.at(i - 1);
        if (!m.rva || !m.il_size || m.impl_flags) continue;
        return 0x06000000u | i;
    }
    return 0;
}

inline uint32_t find_tostring_override(const Module& mod, uint32_t td) {
    const auto& t = mod.tables;
    uint32_t cur = td;
    uint32_t depth = 0;
    while (cur && (cur >> 24) == 2u && depth++ < 64) {
        const auto rid = cur & rid_mask;
        if (!rid || rid > t.count(2)) break;
        const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        for (auto i = t.get(2, rid, 5); i < end; ++i) {
            if (t.string(t.get(6, i, 3)) != "ToString") continue;
            if (!Shape(mod, t.blob(t.get(6, i, 4))).end({0x20, 0, 0x0e})) continue;
            const auto flags = t.get(6, i, 2);
            // Public virtual reuse-slot (not NewSlot 0x100, not Static 0x10, not Abstract 0x400)
            if ((flags & 0x0557u) != 0x0046u) continue;
            const auto& m = mod.image.methods.at(i - 1);
            if (m.rva && m.il_size && !m.impl_flags) return 0x06000000u | i;
        }
        const auto it = mod.classes.find(cur);
        if (it == mod.classes.end() || it->second.value_type) break;
        cur = it->second.base;
    }
    return 0;
}

inline bool derives_from_local(const Module& mod, uint32_t derived, uint32_t base) {
    uint32_t cur = derived;
    uint32_t depth = 0;
    while (cur && depth++ < 64) {
        if (cur == base) return true;
        const auto it = mod.classes.find(cur);
        if (it == mod.classes.end()) return false;
        cur = it->second.base;
    }
    return false;
}

}  // namespace lazy_detail

Call LinkedLazy::candidate(const Module& caller, uint32_t token) {
    const auto& tables = caller.tables;
    const auto row = token & lazy_detail::rid_mask;
    if ((token >> 24) != 10u || !row || row > tables.count(10)) return {};
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7u) != 4u) return {};
    const auto spec_row = parent >> 3;
    if (!spec_row || spec_row > tables.count(27)) return {};
    Shape owner_shape(caller, tables.blob(tables.get(27, spec_row, 0)));
    Type lazy_type;
    if (!lazy_parse_type(caller, owner_shape, lazy_type) || !owner_shape.end()) return {};

    const bool meta = lazy_is_metadata(lazy_type.token);
    const Type payload = lazy_payload_type(caller, lazy_type.token);
    if (payload.kind == Kind::Void) return {};

    const auto name = tables.string(tables.get(10, row, 1));
    Shape sig(caller, tables.blob(tables.get(10, row, 2)));
    constexpr Type integer{Kind::I32};
    Signature result_sig{{}, {}, true};

    const auto match = [&](Type out_type) -> Call {
        result_sig.result = out_type;
        return Call{result_sig, lazy_type, token, Builtin::LinkedLazy, lazy_type.token};
    };

    if (!meta && name == "get_Value" && sig.end({0x20, 0, 0x13, 0})) return match(payload);
    if (!meta && name == "get_IsValueCreated" && sig.end({0x20, 0, 2})) return match(integer);
    if (!meta && name == "ToString" && sig.end({0x20, 0, 0x0e})) return match({Kind::String});
    if (meta && name == "get_Metadata" && sig.end({0x20, 0, 0x13, 1})) return match(integer);
    if (name != ".ctor") return {};

    if (!meta && sig.end({0x20, 1, 1, 0x13, 0})) {
        result_sig.parameters.push_back(payload);
        return match({});
    }
    uint8_t count = 0;
    while (count <= 3 && !sig.take({0x20, count, 1})) ++count;
    if (count > 3) return {};

    if (sig.take({0x15, 0x12})) {
        if (!sig.runtime("Func`1") || !sig.take({1, 0x13, 0})) return {};
        result_sig.parameters.push_back(lazy_detail::find_func_delegate(caller, lazy_type.token));
    }
    if (meta) {
        if (!sig.take({0x13, 1})) return {};
        result_sig.parameters.push_back(integer);
    }
    if (result_sig.parameters.size() == count && sig.end()) return match({});
    result_sig.parameters.push_back(integer);
    if (result_sig.parameters.size() != count) return {};
    if (sig.end({2})) return match({});
    if (sig.take({0x11}) && sig.runtime("LazyThreadSafetyMode", "System.Threading") && sig.end())
        return match({});
    return {};
}

Call LinkedLazy::tostring_candidate(const Module& caller, Type lazy_type, uint32_t object_tostring_member) {
    if (lazy_type.kind != Kind::LazyRef || !lazy_ref_valid(caller, lazy_type.token)) return {};
    return Call{{{Kind::String}, {}, true}, lazy_type, object_tostring_member,
                Builtin::LinkedLazy, lazy_type.token};
}

bool LinkedLazy::matches(const Call& other) const {
    return other.builtin == Builtin::LinkedLazy &&
           other.method == binding_.method &&
           other.owner == binding_.owner &&
           other.id == binding_.id &&
           other.signature.instance == binding_.signature.instance &&
           other.signature.result == binding_.signature.result &&
           other.signature.parameters == binding_.signature.parameters;
}

struct LinkedLazy::Binder {
    LinkedLazy& graph;
    const Module& core;
    uint32_t lazy1_type = 0;
    uint32_t lazy2_type = 0;
    uint32_t helper_type = 0;
    uint32_t state_enum = 0;
    uint32_t mode_enum = 0;
    uint32_t object_type = 0;
    uint32_t exception_type = 0;
    uint32_t dispatch_type = 0;
    uint32_t dispatch_state_type = 0;
    uint32_t sr_type = 0;
    uint32_t func1_type = 0;
    uint32_t arg_null_type = 0;
    uint32_t arg_range_type = 0;
    uint32_t invalid_op_type = 0;
    uint32_t missing_member_type = 0;
    uint32_t missing_method_type = 0;
    uint32_t monitor_type = 0;
    uint32_t leave_action_type = 0;
    uint32_t interlocked_type = 0;
    uint32_t activator_type = 0;
    uint32_t spinwait_type = 0;
    uint32_t volatile_mod = 0;

    // Authenticated CoreLib field tokens
    uint32_t f_helper_none_ctor = 0;
    uint32_t f_helper_none_factory = 0;
    uint32_t f_helper_pub_ctor = 0;
    uint32_t f_helper_pub_factory = 0;
    uint32_t f_helper_pub_wait = 0;
    uint32_t f_helper_state = 0;
    uint32_t f_helper_dispatch = 0;
    uint32_t f_dispatch_ex = 0;
    uint32_t f_dispatch_state = 0;

    std::map<uint32_t, uint32_t> method_indices{};

    enum class Slot : uint8_t {
        Int, Lazy, Helper, Factory, Payload, Exception, Dispatch, Object, String, Null,
        StateAddr, BoolAddr, PayloadAddr, DispatchStateAddr, SpinAddr
    };

    static bool slot_compat(Slot expected, Slot actual) {
        if (expected == actual) return true;
        if (actual == Slot::Null && (expected == Slot::Helper || expected == Slot::Factory ||
                                     expected == Slot::String || expected == Slot::Object ||
                                     expected == Slot::Exception || expected == Slot::Dispatch ||
                                     expected == Slot::Payload))
            return true;
        if (expected == Slot::Object && (actual == Slot::Helper || actual == Slot::Factory ||
                                         actual == Slot::String || actual == Slot::Exception ||
                                         actual == Slot::Dispatch || actual == Slot::Lazy ||
                                         actual == Slot::Payload))
            return true;
        return false;
    }

    static bool slots_mergeable(Slot& dst, Slot src) {
        if (dst == src) return true;
        if (dst == Slot::Null && slot_compat(src, Slot::Null)) { dst = src; return true; }
        if (src == Slot::Null && slot_compat(dst, Slot::Null)) return true;
        return false;
    }

    static Slot local_to_slot(LocalKind k) {
        switch (k) {
        case LocalKind::Int: return Slot::Int;
        case LocalKind::Lazy: return Slot::Lazy;
        case LocalKind::Helper: return Slot::Helper;
        case LocalKind::Factory: return Slot::Factory;
        case LocalKind::Payload: return Slot::Payload;
        case LocalKind::Exception: return Slot::Exception;
        case LocalKind::Dispatch: return Slot::Dispatch;
        case LocalKind::Object: return Slot::Object;
        case LocalKind::String: return Slot::String;
        default: lazy_detail::fail_lazy("unsupported lazy local slot");
        }
    }

    struct Flow {
        std::vector<Slot> stack;
        bool reached = false;

        void push(Slot s, uint32_t max_stack) {
            lazy_detail::require(stack.size() < max_stack && stack.size() < 16u, "lazy stack overflow");
            stack.push_back(s);
        }

        Slot pop_any() {
            lazy_detail::require(!stack.empty(), "lazy stack underflow");
            const Slot s = stack.back();
            stack.pop_back();
            return s;
        }

        void pop(Slot expected) {
            const Slot actual = pop_any();
            lazy_detail::require(slot_compat(expected, actual), "lazy stack type mismatch");
        }

        bool merge(const Flow& incoming) {
            if (!reached) {
                *this = incoming;
                reached = true;
                return true;
            }
            lazy_detail::require(stack.size() == incoming.stack.size(), "lazy stack height mismatch");
            bool changed = false;
            for (size_t i = 0; i < stack.size(); ++i) {
                const Slot prev = stack[i];
                lazy_detail::require(slots_mergeable(stack[i], incoming.stack[i]), "lazy stack merge mismatch");
                if (stack[i] != prev) changed = true;
            }
            return changed;
        }
    };

    void validate_core_types() {
        using lazy_detail::require;
        using lazy_detail::find_core_type;
        using lazy_detail::is_core_type;
        const auto& t = core.tables;

        object_type = find_core_type(core, "System", "Object");
        state_enum = find_core_type(core, "System", "LazyState");
        mode_enum = find_core_type(core, "System.Threading", "LazyThreadSafetyMode");
        exception_type = find_core_type(core, "System", "Exception");
        dispatch_type = find_core_type(core, "System.Runtime.ExceptionServices", "ExceptionDispatchInfo");
        sr_type = find_core_type(core, "System", "SR");
        func1_type = find_core_type(core, "System", "Func`1");
        arg_null_type = find_core_type(core, "System", "ArgumentNullException");
        arg_range_type = find_core_type(core, "System", "ArgumentOutOfRangeException");
        invalid_op_type = find_core_type(core, "System", "InvalidOperationException");
        missing_member_type = find_core_type(core, "System", "MissingMemberException");
        missing_method_type = find_core_type(core, "System", "MissingMethodException");
        monitor_type = find_core_type(core, "System.Threading", "Monitor");
        interlocked_type = find_core_type(core, "System.Threading", "Interlocked");
        activator_type = find_core_type(core, "System", "Activator");
        spinwait_type = find_core_type(core, "System.Threading", "SpinWait");
        volatile_mod = find_core_type(core, "System.Runtime.CompilerServices", "IsVolatile");

        require(object_type && state_enum && mode_enum && exception_type && dispatch_type && sr_type &&
                func1_type && arg_null_type && arg_range_type && invalid_op_type && missing_member_type &&
                missing_method_type && monitor_type && interlocked_type && activator_type &&
                spinwait_type && volatile_mod,
                "missing CoreLib lazy dependency type");

        // Authenticate System.LazyState constants (0..9)
        require(lazy_detail::verify_enum_constants(core, state_enum, {
            {"NoneViaConstructor", 0},
            {"NoneViaFactory", 1},
            {"NoneException", 2},
            {"PublicationOnlyViaConstructor", 3},
            {"PublicationOnlyViaFactory", 4},
            {"PublicationOnlyWait", 5},
            {"PublicationOnlyException", 6},
            {"ExecutionAndPublicationViaConstructor", 7},
            {"ExecutionAndPublicationViaFactory", 8},
            {"ExecutionAndPublicationException", 9},
        }), "tampered CoreLib LazyState enum");

        // Authenticate System.Threading.LazyThreadSafetyMode constants (0..2)
        require(lazy_detail::verify_enum_constants(core, mode_enum, {
            {"None", 0},
            {"PublicationOnly", 1},
            {"ExecutionAndPublication", 2},
        }), "tampered CoreLib LazyThreadSafetyMode enum");

        // Authenticate System.LazyHelper fields
        require(is_core_type(core, helper_type, "System", "LazyHelper"), "invalid CoreLib LazyHelper");
        {
            const auto rid = helper_type & lazy_detail::rid_mask;
            const auto base = t.get(2, rid, 3);
            require(!(base & 3u) && (0x02000000u | (base >> 2)) == object_type, "invalid LazyHelper base");
            const auto first = t.get(2, rid, 4);
            const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
            for (auto i = first; i < end; ++i) {
                const auto name = t.string(t.get(4, i, 1));
                const auto flags = t.get(4, i, 0);
                Shape fs(core, t.blob(t.get(4, i, 2)));
                const uint32_t tok = 0x04000000u | i;
                uint32_t ft = 0;
                if (name == "NoneViaConstructor" && (flags & 0x30u) == 0x30u &&
                    fs.take({6, 0x12}) && fs.type_def(ft) && ft == helper_type && fs.end())
                    f_helper_none_ctor = tok;
                else if (name == "NoneViaFactory" && (flags & 0x30u) == 0x30u &&
                    fs.take({6, 0x12}) && fs.type_def(ft) && ft == helper_type && fs.end())
                    f_helper_none_factory = tok;
                else if (name == "PublicationOnlyViaConstructor" && (flags & 0x30u) == 0x30u &&
                    fs.take({6, 0x12}) && fs.type_def(ft) && ft == helper_type && fs.end())
                    f_helper_pub_ctor = tok;
                else if (name == "PublicationOnlyViaFactory" && (flags & 0x30u) == 0x30u &&
                    fs.take({6, 0x12}) && fs.type_def(ft) && ft == helper_type && fs.end())
                    f_helper_pub_factory = tok;
                else if (name == "PublicationOnlyWaitForOtherThreadToPublish" && (flags & 0x30u) == 0x30u &&
                    fs.take({6, 0x12}) && fs.type_def(ft) && ft == helper_type && fs.end())
                    f_helper_pub_wait = tok;
                else if (name == "<State>k__BackingField" && !(flags & 0x10u) &&
                    fs.take({6, 0x11}) && fs.type_def(ft) && ft == state_enum && fs.end())
                    f_helper_state = tok;
                else if (name == "_exceptionDispatch" && !(flags & 0x10u) &&
                    fs.take({6, 0x12}) && fs.type_def(ft) && ft == dispatch_type && fs.end())
                    f_helper_dispatch = tok;
                else lazy_detail::fail_lazy("unexpected CoreLib LazyHelper field");
            }
            require(f_helper_none_ctor && f_helper_none_factory && f_helper_pub_ctor &&
                    f_helper_pub_factory && f_helper_pub_wait && f_helper_state && f_helper_dispatch,
                    "incomplete CoreLib LazyHelper layout");
        }

        // Authenticate System.Lazy`1 fields (_state, _factory, _value)
        require(is_core_type(core, lazy1_type, "System", "Lazy`1"), "invalid CoreLib Lazy`1");
        {
            const auto rid = lazy1_type & lazy_detail::rid_mask;
            const auto base = t.get(2, rid, 3);
            require(!(base & 3u) && (0x02000000u | (base >> 2)) == object_type, "invalid Lazy`1 base");
            const auto first = t.get(2, rid, 4);
            const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
            bool has_state = false, has_factory = false, has_value = false;
            for (auto i = first; i < end; ++i) {
                const auto name = t.string(t.get(4, i, 1));
                const auto flags = t.get(4, i, 0);
                require(!(flags & 0x10u), "unexpected static Lazy`1 field");
                Shape fs(core, t.blob(t.get(4, i, 2)));
                uint32_t ft = 0, mod = 0;
                if (name == "_state" && fs.take({6, 0x1f}) && fs.type_def(mod) && mod == volatile_mod &&
                    fs.take({0x12}) && fs.type_def(ft) && ft == helper_type && fs.end())
                    has_state = true;
                else if (name == "_factory" && fs.take({6, 0x15, 0x12}) && fs.type_def(ft) &&
                    ft == func1_type && fs.end({1, 0x13, 0}))
                    has_factory = true;
                else if (name == "_value" && fs.end({6, 0x13, 0}))
                    has_value = true;
                else lazy_detail::fail_lazy("unexpected CoreLib Lazy`1 field");
            }
            require(has_state && has_factory && has_value, "incomplete CoreLib Lazy`1 layout");
        }

        // Authenticate System.Lazy`2 if needed
        if (lazy2_type) {
            require(is_core_type(core, lazy2_type, "System", "Lazy`2"), "invalid CoreLib Lazy`2");
            const auto rid = lazy2_type & lazy_detail::rid_mask;
            const auto first = t.get(2, rid, 4);
            const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
            require(first && end == first + 1 && !(t.get(4, first, 0) & 0x10u) &&
                    t.string(t.get(4, first, 1)) == "_metadata" &&
                    Shape(core, t.blob(t.get(4, first, 2))).end({6, 0x13, 1}),
                    "invalid CoreLib Lazy`2 layout");
        }

        // Locate ExceptionDispatchInfo fields (_exception, _dispatchState)
        {
            const auto rid = dispatch_type & lazy_detail::rid_mask;
            const auto first = t.get(2, rid, 4);
            const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
            for (auto i = first; i < end; ++i) {
                const auto name = t.string(t.get(4, i, 1));
                Shape fs(core, t.blob(t.get(4, i, 2)));
                uint32_t ft = 0;
                if (name == "_exception" && fs.take({6, 0x12}) && fs.type_def(ft) &&
                    ft == exception_type && fs.end())
                    f_dispatch_ex = 0x04000000u | i;
                else if (name == "_dispatchState" && fs.take({6, 0x11}) && fs.type_def(ft) && fs.end()) {
                    f_dispatch_state = 0x04000000u | i;
                    dispatch_state_type = ft;
                }
            }
            require(f_dispatch_ex && f_dispatch_state && dispatch_state_type,
                    "invalid CoreLib ExceptionDispatchInfo layout");
        }

        // Locate Monitor.LeaveHelperAction nested enum
        for (uint32_t i = 1; i <= t.count(41); ++i) {
            if ((0x02000000u | t.get(41, i, 1)) == monitor_type) {
                const uint32_t nested = 0x02000000u | t.get(41, i, 0);
                if (t.string(t.get(2, nested & lazy_detail::rid_mask, 1)) == "LeaveHelperAction") {
                    leave_action_type = nested;
                    break;
                }
            }
        }
        require(leave_action_type != 0, "missing CoreLib Monitor.LeaveHelperAction");
    }

    // Parse a CoreLib method signature into parameter and result Slot types.
    void method_slots(const Method& m, std::vector<Slot>& params, Slot& result, bool& has_result) const {
        using lazy_detail::require;
        params.clear();
        has_result = false;
        result = Slot::Int;
        const uint32_t owner = core.owners.at(m.token);
        Shape sig(core, {m.signature_offset, m.signature_size});
        uint8_t cc = 0;
        require(sig.remaining() >= 3, "short CoreLib lazy signature");
        for (uint8_t c : {uint8_t(0x00), uint8_t(0x10), uint8_t(0x20)}) {
            if (sig.take({c})) { cc = c; break; }
        }
        const bool is_inst = (cc & 0x20u) != 0;
        if (cc & 0x10u) {
            // Generic method arity 1 (CreateViaDefaultConstructor<T>)
            require(sig.take({1}), "unsupported generic arity in lazy method");
        }
        uint8_t count = 0;
        while (count <= 5 && !sig.take({count})) ++count;
        require(count <= 5, "too many parameters in lazy method");
        if (is_inst) {
            if (owner == lazy1_type || owner == lazy2_type) params.push_back(Slot::Lazy);
            else if (owner == helper_type) params.push_back(Slot::Helper);
            else if (owner == dispatch_type) params.push_back(Slot::Dispatch);
            else if (owner == object_type) params.push_back(Slot::Object);
            else lazy_detail::fail_lazy("unexpected instance owner in lazy graph");
        }
        auto read_slot = [&](bool allow_void) -> std::pair<bool, Slot> {
            if (allow_void && sig.take({1})) return {false, Slot::Int};
            if (sig.take({2}) || sig.take({8})) return {true, Slot::Int};
            if (sig.take({0x0e})) return {true, Slot::String};
            if (sig.take({0x1c})) return {true, Slot::Object};
            if (sig.take({0x13, 0}) || sig.take({0x1e, 0})) return {true, Slot::Payload};
            if (sig.take({0x13, 1})) return {true, Slot::Int}; // Lazy<int, int> TMetadata
            if (sig.take({0x10, 2})) return {true, Slot::BoolAddr};
            uint32_t td = 0;
            if (sig.take({0x11}) && sig.type_def(td)) {
                if (td == state_enum || td == mode_enum || td == leave_action_type) return {true, Slot::Int};
                lazy_detail::fail_lazy("unsupported value parameter in lazy method");
            }
            if (sig.take({0x12}) && sig.type_def(td)) {
                if (td == helper_type) return {true, Slot::Helper};
                if (td == exception_type) return {true, Slot::Exception};
                if (td == dispatch_type) return {true, Slot::Dispatch};
                lazy_detail::fail_lazy("unsupported class parameter in lazy method");
            }
            if (sig.take({0x15, 0x12}) && sig.type_def(td) && td == func1_type && sig.take({1, 0x13, 0})) {
                return {true, Slot::Factory};
            }
            lazy_detail::fail_lazy("unsupported signature slot in lazy method");
        };
        const auto ret = read_slot(true);
        has_result = ret.first;
        result = ret.second;
        for (uint8_t i = 0; i < count; ++i) {
            const auto p = read_slot(false);
            params.push_back(p.second);
        }
        require(sig.end(), "trailing bytes in CoreLib lazy signature");
    }

    std::vector<LocalKind> decode_locals(const Method& m) const {
        using lazy_detail::require;
        std::vector<LocalKind> result;
        if (!m.local_signature) {
            require(!m.local_count, "mismatched lazy local count");
            return result;
        }
        const auto row = m.local_signature & lazy_detail::rid_mask;
        require((m.local_signature >> 24) == 17u && row && row <= core.tables.count(17), "invalid lazy locals");
        Shape sig(core, core.tables.blob(core.tables.get(17, row, 0)));
        require(sig.take({7}), "invalid lazy local sig tag");
        uint8_t count = 0;
        while (count <= 8 && !sig.take({count})) ++count;
        require(count == m.local_count, "lazy local count mismatch");
        for (uint8_t i = 0; i < count; ++i) {
            uint32_t td = 0;
            if (sig.take({2}) || sig.take({8})) result.push_back(LocalKind::Int);
            else if (sig.take({0x13, 0}) || sig.take({0x1e, 0})) result.push_back(LocalKind::Payload);
            else if (sig.take({0x1c})) result.push_back(LocalKind::Object);
            else if (sig.take({0x0e})) result.push_back(LocalKind::String);
            else if (sig.take({0x11}) && sig.type_def(td)) {
                if (td == state_enum || td == mode_enum || td == leave_action_type)
                    result.push_back(LocalKind::Int);
                else if (td == spinwait_type)
                    result.push_back(LocalKind::SpinWait);
                else lazy_detail::fail_lazy("unsupported value local in lazy method");
            } else if (sig.take({0x12}) && sig.type_def(td)) {
                if (td == helper_type) result.push_back(LocalKind::Helper);
                else if (td == exception_type) result.push_back(LocalKind::Exception);
                else if (td == dispatch_type) result.push_back(LocalKind::Dispatch);
                else lazy_detail::fail_lazy("unsupported ref local in lazy method");
            } else if (sig.take({0x15, 0x12}) && sig.type_def(td) && td == func1_type &&
                       sig.take({1, 0x13, 0})) {
                result.push_back(LocalKind::Factory);
            } else {
                lazy_detail::fail_lazy("unsupported local type in lazy method");
            }
        }
        require(sig.end(), "trailing bytes in lazy locals");
        return result;
    }

    // Resolve a field token (FieldDef in CoreLib or MemberRef on Lazy<T>/Lazy<T,TMetadata>).
    std::pair<Op, Slot> resolve_field(uint32_t token, bool is_static, bool is_address) const {
        using lazy_detail::require;
        const auto& t = core.tables;
        if ((token >> 24) == 4u) {
            if (is_static) {
                require(!is_address, "unsupported static field address in lazy");
                if (token == f_helper_none_ctor) return {Op::HelperStaticNoneCtor, Slot::Helper};
                if (token == f_helper_none_factory) return {Op::HelperStaticNoneFactory, Slot::Helper};
                if (token == f_helper_pub_ctor) return {Op::HelperStaticPubCtor, Slot::Helper};
                if (token == f_helper_pub_factory) return {Op::HelperStaticPubFactory, Slot::Helper};
                if (token == f_helper_pub_wait) return {Op::HelperStaticPubWait, Slot::Helper};
                lazy_detail::fail_lazy("unsupported static field in lazy");
            }
            if (token == f_helper_state && !is_address) return {Op::HelperState, Slot::Int};
            if (token == f_helper_dispatch && !is_address) return {Op::HelperDispatch, Slot::Dispatch};
            if (token == f_dispatch_ex && !is_address) return {Op::DispatchFieldException, Slot::Exception};
            if (token == f_dispatch_state && is_address) return {Op::DispatchFieldState, Slot::DispatchStateAddr};
            lazy_detail::fail_lazy("unsupported CoreLib FieldDef in lazy");
        }
        require(!is_static && (token >> 24) == 10u, "expected MemberRef field in lazy");
        const auto row = token & lazy_detail::rid_mask;
        require(row && row <= t.count(10), "invalid lazy field MemberRef");
        const auto parent = t.get(10, row, 0);
        require((parent & 7u) == 4u && (parent >> 3) && (parent >> 3) <= t.count(27), "invalid lazy field parent");
        Shape ps(core, t.blob(t.get(27, parent >> 3, 0)));
        uint32_t td = 0;
        const auto name = t.string(t.get(10, row, 1));
        Shape fs(core, t.blob(t.get(10, row, 2)));
        if (ps.take({0x15, 0x12}) && ps.type_def(td) && td == lazy1_type && ps.end({1, 0x13, 0})) {
            uint32_t mod = 0, ft = 0;
            if (name == "_state" && fs.take({6, 0x1f}) && fs.type_def(mod) && mod == volatile_mod &&
                fs.take({0x12}) && fs.type_def(ft) && ft == helper_type && fs.end()) {
                return {Op::FieldState, is_address ? Slot::StateAddr : Slot::Helper};
            }
            if (name == "_factory" && !is_address && fs.take({6, 0x15, 0x12}) && fs.type_def(ft) &&
                ft == func1_type && fs.end({1, 0x13, 0})) {
                return {Op::FieldFactory, Slot::Factory};
            }
            if (name == "_value" && !is_address && fs.end({6, 0x13, 0})) {
                return {Op::FieldValue, Slot::Payload};
            }
        } else {
            Shape ps2(core, t.blob(t.get(27, parent >> 3, 0)));
            if (lazy2_type && ps2.take({0x15, 0x12}) && ps2.type_def(td) && td == lazy2_type &&
                ps2.end({2, 0x13, 0, 0x13, 1}) && name == "_metadata" && !is_address && fs.end({6, 0x13, 1})) {
                return {Op::FieldMetadata, Slot::Int};
            }
        }
        lazy_detail::fail_lazy("unsupported lazy MemberRef field");
    }

    // Bind a CoreLib MethodDef recursively and return its index in graph.bodies_.
    uint32_t bind_method(uint32_t token) {
        using lazy_detail::require;
        const auto existing = method_indices.find(token);
        if (existing != method_indices.end()) return existing->second;
        require(graph.bodies_.size() < 48u, "lazy CoreLib graph size limit");
        const auto& m = lazy_detail::core_method(core, token);
        require(m.il_size <= 256u && m.max_stack <= 8u, "lazy CoreLib method size limit");

        const uint32_t index = static_cast<uint32_t>(graph.bodies_.size());
        method_indices.emplace(token, index);
        graph.bodies_.emplace_back();
        {
            auto& b = graph.bodies_[index];
            b.fn.method = &m;
            b.fn.origin = &core.image;
            b.fn.owner = core.owners.at(token);
            decode(core, b.fn);
            require(!b.fn.code.empty(), "empty CoreLib lazy method");
            b.edges.resize(b.fn.code.size());
            b.locals = decode_locals(m);

            if (m.has_sections) {
                const auto& bytes = core.image.bytes;
                require(m.body_offset <= bytes.size() && m.body_size <= bytes.size() - m.body_offset,
                        "invalid lazy EH body range");
                const auto body_end = m.body_offset + m.body_size;
                const auto code_end = m.il_offset + m.il_size;
                const auto padding = (4u - (code_end & 3u)) & 3u;
                require(body_end >= code_end && body_end - code_end >= padding + 4u, "missing lazy EH section");
                const auto start = code_end + padding;
                const metadata::ByteReader r(bytes, {start, body_end - start});
                const auto flags = r.read8(start);
                const bool more = (flags & 0x80u) != 0;
                const bool fat = (flags & 0x40u) != 0;
                const size_t sec_size = fat ? (r.read32(start) >> 8) : r.read8(start + 1);
                require(!more && (flags & 0x3fu) == 1u && sec_size > 4u && sec_size <= body_end - start,
                        "unsupported lazy EH section");
                semantics::Regions regions;
                require(regions.decode_typed(bytes.data() + start, sec_size, static_cast<uint32_t>(m.il_size)) ==
                            semantics::RegionStatus::Ok,
                        "invalid lazy EH clauses");
                auto il_to_index = [&](uint32_t il_off) -> uint32_t {
                    if (il_off == m.il_size) return static_cast<uint32_t>(b.fn.code.size());
                    for (uint32_t ci = 0; ci < b.fn.code.size(); ++ci) {
                        if (b.fn.code[ci].il == il_off) return ci;
                    }
                    lazy_detail::fail_lazy("invalid lazy EH instruction offset");
                };
                for (const auto& clause : regions.clauses()) {
                    require(clause.filter == UINT32_MAX && !clause.fault, "unsupported filter/fault in lazy");
                    LazyHandler lh;
                    lh.begin = il_to_index(clause.guarded.begin);
                    lh.end = il_to_index(clause.guarded.end);
                    lh.handler = il_to_index(clause.handler.begin);
                    lh.handler_end = il_to_index(clause.handler.end);
                    require(lh.begin < lh.end && lh.end <= b.fn.code.size() &&
                            lh.handler < lh.handler_end && lh.handler_end <= b.fn.code.size(),
                            "invalid EH range in lazy");
                    if (clause.catch_token == 0) {
                        lh.is_finally = true;
                    } else if (clause.catch_token == exception_type) {
                        lh.catch_reason = "Exception";
                    } else if (clause.catch_token == missing_method_type) {
                        lh.catch_reason = "MissingMethodException";
                    } else {
                        lazy_detail::fail_lazy("unsupported catch type in lazy");
                    }
                    b.handlers.push_back(std::move(lh));
                }
            }
            graph.bytes_ += b.fn.code.size() * (sizeof(Instruction) + sizeof(Edge)) +
                            b.handlers.size() * sizeof(LazyHandler);
        }

        // Verify CFG and bind outgoing edges. Note: recursive bind_method calls may
        // grow graph.bodies_, so always re-index graph.bodies_[index] after any bind_method!
        std::vector<Slot> params;
        Slot result_slot = Slot::Int;
        bool has_result = false;
        method_slots(m, params, result_slot, has_result);

        const size_t code_len = graph.bodies_[index].fn.code.size();
        const uint32_t max_stack = m.max_stack;
        std::vector<Flow> flows(code_len);
        flows[0].reached = true;

        bool changed = true;
        uint32_t iterations = 0;
        while (changed) {
            changed = false;
            require(++iterations <= 64u, "lazy verification convergence limit");

            // Seed EH handler entries whenever any instruction in their try block is reached.
            for (const auto& h : graph.bodies_[index].handlers) {
                bool try_reached = false;
                for (uint32_t p = h.begin; p < h.end; ++p) {
                    if (flows[p].reached) { try_reached = true; break; }
                }
                if (try_reached) {
                    Flow entry;
                    entry.reached = true;
                    if (!h.is_finally) entry.stack.push_back(Slot::Exception);
                    if (flows[h.handler].merge(entry)) changed = true;
                }
            }

            for (size_t pc = 0; pc < code_len; ++pc) {
                if (!flows[pc].reached) continue;
                const Instruction ins = graph.bodies_[index].fn.code[pc];
                Flow st = flows[pc];

                require(!ins.read_only && !ins.tail && !ins.alignment, "unsupported prefix in lazy");
                if (ins.is_volatile) {
                    require(ins.op == 0x7bu || ins.op == 0x7du, "invalid volatile prefix in lazy");
                }
                if (ins.constraint) {
                    require(ins.op == 0x6fu, "invalid constrained prefix in lazy");
                }

                bool falls_through = true;
                Edge edge = graph.bodies_[index].edges[pc];

                auto branch_to = [&](uint32_t target) {
                    require(target < code_len, "invalid branch target in lazy");
                    if (flows[target].merge(st)) changed = true;
                };

                switch (ins.op) {
                case 0x00: break;
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0xfe09:
                    require(ins.operand < params.size(), "lazy ldarg out of range");
                    st.push(params[ins.operand], max_stack);
                    break;
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0xfe0c:
                    require(ins.operand < graph.bodies_[index].locals.size(), "lazy ldloc out of range");
                    st.push(local_to_slot(graph.bodies_[index].locals[ins.operand]), max_stack);
                    break;
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: case 0xfe0e:
                    require(ins.operand < graph.bodies_[index].locals.size(), "lazy stloc out of range");
                    st.pop(local_to_slot(graph.bodies_[index].locals[ins.operand]));
                    break;
                case 0x12: case 0xfe0d: {
                    require(ins.operand < graph.bodies_[index].locals.size(), "lazy ldloca out of range");
                    const auto lk = graph.bodies_[index].locals[ins.operand];
                    if (lk == LocalKind::Int) st.push(Slot::BoolAddr, max_stack);
                    else if (lk == LocalKind::Payload) st.push(Slot::PayloadAddr, max_stack);
                    else if (lk == LocalKind::SpinWait) st.push(Slot::SpinAddr, max_stack);
                    else lazy_detail::fail_lazy("unsupported ldloca local kind in lazy");
                    break;
                }
                case 0x14:
                    st.push(Slot::Null, max_stack);
                    break;
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
                case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                    st.push(Slot::Int, max_stack);
                    break;
                case 0x25: {
                    require(!st.stack.empty(), "lazy dup on empty stack");
                    const Slot top = st.stack.back();
                    st.push(top, max_stack);
                    break;
                }
                case 0x26:
                    st.pop_any();
                    break;
                case 0x47: // ldind.u1
                    st.pop(Slot::BoolAddr);
                    st.push(Slot::Int, max_stack);
                    break;
                case 0x52: // stind.i1
                    st.pop(Slot::Int);
                    st.pop(Slot::BoolAddr);
                    break;
                case 0xfe01: // ceq
                case 0xfe03: { // cgt.un
                    const Slot b = st.pop_any();
                    const Slot a = st.pop_any();
                    require(slot_compat(a, b) || slot_compat(b, a), "incompatible lazy comparison");
                    st.push(Slot::Int, max_stack);
                    break;
                }
                case 0x2b: case 0x38: // br
                    falls_through = false;
                    branch_to(ins.target);
                    break;
                case 0x2c: case 0x39: // brfalse
                case 0x2d: case 0x3a: { // brtrue
                    const Slot cond = st.pop_any();
                    require(cond == Slot::Int || cond == Slot::Helper || cond == Slot::Factory ||
                            cond == Slot::Object || cond == Slot::String || cond == Slot::Null,
                            "invalid lazy branch condition");
                    branch_to(ins.target);
                    break;
                }
                case 0x2e: case 0x3b: // beq
                case 0x33: case 0x40: { // bne.un
                    const Slot b = st.pop_any();
                    const Slot a = st.pop_any();
                    require(slot_compat(a, b) || slot_compat(b, a), "incompatible lazy branch compare");
                    branch_to(ins.target);
                    break;
                }
                case 0x45: { // switch
                    st.pop(Slot::Int);
                    for (uint32_t target : ins.targets) branch_to(target);
                    break;
                }
                case 0x72: { // ldstr
                    if (edge.op == Op::None) {
                        const auto text = metadata::UserStringHeap(core.pe).read(
                            ins.operand, m.il_offset + ins.il + 1, 256);
                        edge.op = Op::UserString;
                        edge.target = static_cast<uint32_t>(graph.user_strings_.size());
                        graph.user_strings_.push_back(text);
                        graph.bytes_ += text.size() * sizeof(char16_t);
                    }
                    st.push(Slot::String, max_stack);
                    break;
                }
                case 0x7b: case 0x7c: case 0x7d: { // ldfld / ldflda / stfld
                    const auto [op, fslot] = resolve_field(ins.operand, false, ins.op == 0x7cu);
                    edge.op = op;
                    const Slot owner_slot = (op == Op::HelperState || op == Op::HelperDispatch) ? Slot::Helper :
                                            (op == Op::DispatchFieldException || op == Op::DispatchFieldState) ? Slot::Dispatch :
                                            Slot::Lazy;
                    if (ins.op == 0x7du) {
                        st.pop(fslot);
                        st.pop(owner_slot);
                    } else {
                        st.pop(owner_slot);
                        st.push(fslot, max_stack);
                    }
                    break;
                }
                case 0x7e: case 0x80: { // ldsfld / stsfld
                    const auto [op, fslot] = resolve_field(ins.operand, true, false);
                    edge.op = op;
                    if (ins.op == 0x80u) {
                        require(core.owners.at(token) == helper_type && m.name == ".cctor",
                                "stsfld only allowed in LazyHelper..cctor");
                        st.pop(fslot);
                    } else {
                        graph.bodies_[index].needs_helper_cctor = true;
                        st.push(fslot, max_stack);
                    }
                    break;
                }
                case 0xfe15: { // initobj
                    require(ins.operand == spinwait_type, "unsupported initobj in lazy");
                    st.pop(Slot::SpinAddr);
                    edge.op = Op::SpinWaitInit;
                    break;
                }
                case 0x28: case 0x6f: case 0x73: { // call / callvirt / newobj
                    bind_call_edge(index, ins, st, edge, max_stack);
                    break;
                }
                case 0x7a: // throw
                    st.pop(Slot::Exception);
                    require(st.stack.empty(), "lazy throw stack not empty");
                    falls_through = false;
                    break;
                case 0xfe1a: { // rethrow
                    bool in_catch = false;
                    for (const auto& h : graph.bodies_[index].handlers) {
                        if (!h.is_finally && pc >= h.handler && pc < h.handler_end) in_catch = true;
                    }
                    require(in_catch && st.stack.empty(), "invalid lazy rethrow");
                    falls_through = false;
                    break;
                }
                case 0xdd: case 0xde: { // leave / leave.s
                    st.stack.clear();
                    falls_through = false;
                    branch_to(ins.target);
                    break;
                }
                case 0xdc: { // endfinally
                    bool in_finally = false;
                    for (const auto& h : graph.bodies_[index].handlers) {
                        if (h.is_finally && pc >= h.handler && pc < h.handler_end) in_finally = true;
                    }
                    require(in_finally && st.stack.empty(), "invalid lazy endfinally");
                    falls_through = false;
                    break;
                }
                case 0x2a: // ret
                    if (has_result) st.pop(result_slot);
                    require(st.stack.empty(), "lazy ret stack not empty");
                    falls_through = false;
                    break;
                default:
                    lazy_detail::fail_lazy("unsupported opcode in CoreLib lazy body");
                }

                graph.bodies_[index].edges[pc] = edge;
                if (falls_through) {
                    require(pc + 1 < code_len, "lazy IL fallthrough past end");
                    if (flows[pc + 1].merge(st)) changed = true;
                }
            }
        }
        return index;
    }

    void bind_call_edge(uint32_t body_index, const Instruction& ins, Flow& st, Edge& edge, uint32_t max_stack) {
        using lazy_detail::require;
        const auto& t = core.tables;

        // Constrained callvirt System.Object::ToString
        if (ins.constraint) {
            require(ins.op == 0x6fu, "constrained must be callvirt");
            const auto crow = ins.constraint & lazy_detail::rid_mask;
            require((ins.constraint >> 24) == 27u && crow && crow <= t.count(27) &&
                    Shape(core, t.blob(t.get(27, crow, 0))).end({0x13, 0}),
                    "invalid constrained type in Lazy.ToString");
            const auto& obj_ts = lazy_detail::core_method(core, ins.operand);
            require(core.owners.at(obj_ts.token) == object_type && obj_ts.name == "ToString" &&
                    Shape(core, {obj_ts.signature_offset, obj_ts.signature_size}).end({0x20, 0, 0x0e}),
                    "invalid constrained target in Lazy.ToString");
            st.pop(Slot::PayloadAddr);
            st.push(Slot::String, max_stack);
            edge.op = Op::ValueToString;
            edge.service = &obj_ts;
            return;
        }

        // MethodSpec calls (2B)
        if ((ins.operand >> 24) == 43u) {
            require(ins.op == 0x28u, "MethodSpec in lazy must be call");
            const auto row = ins.operand & lazy_detail::rid_mask;
            require(row && row <= t.count(43), "invalid MethodSpec in lazy");
            const auto coded = t.get(43, row, 0);
            require((coded & 1u) == 0u, "unexpected MemberRef MethodSpec in lazy");
            const uint32_t target_tok = 0x06000000u | (coded >> 1);
            const auto& target = lazy_detail::core_method(core, target_tok);
            const uint32_t towner = core.owners.at(target_tok);
            Shape inst(core, t.blob(t.get(43, row, 1)));
            if (towner == helper_type && target.name == "CreateViaDefaultConstructor" &&
                inst.end({0x0a, 1, 0x13, 0})) {
                const uint32_t callee = bind_method(target_tok);
                st.push(Slot::Payload, max_stack);
                edge.op = Op::CoreCall;
                edge.target = callee;
                return;
            }
            if (towner == activator_type && target.name == "CreateInstance" &&
                inst.end({0x0a, 1, 0x1e, 0}) &&
                Shape(core, {target.signature_offset, target.signature_size}).end({0x10, 1, 0, 0x1e, 0})) {
                st.push(Slot::Payload, max_stack);
                edge.op = Op::ActivatorCreate;
                edge.service = &target;
                return;
            }
            uint32_t ht = 0;
            if (towner == interlocked_type && target.name == "CompareExchange" &&
                inst.take({0x0a, 1, 0x12}) && inst.type_def(ht) && ht == helper_type && inst.end() &&
                Shape(core, {target.signature_offset, target.signature_size}).end(
                    {0x10, 1, 3, 0x1e, 0, 0x10, 0x1e, 0, 0x1e, 0, 0x1e, 0})) {
                st.pop(Slot::Helper);
                st.pop(Slot::Helper);
                st.pop(Slot::StateAddr);
                st.push(Slot::Helper, max_stack);
                edge.op = Op::InterlockedCas;
                edge.service = &target;
                return;
            }
            lazy_detail::fail_lazy("unsupported MethodSpec in lazy");
        }

        // MemberRef calls (0A) -> Lazy<T> / Lazy<T,TMetadata> self-calls or Func<T>::Invoke
        if ((ins.operand >> 24) == 10u) {
            const auto row = ins.operand & lazy_detail::rid_mask;
            require(row && row <= t.count(10), "invalid MemberRef call in lazy");
            const auto parent = t.get(10, row, 0);
            require((parent & 7u) == 4u && (parent >> 3) && (parent >> 3) <= t.count(27),
                    "invalid MemberRef parent in lazy");
            Shape ps(core, t.blob(t.get(27, parent >> 3, 0)));
            const auto name = t.string(t.get(10, row, 1));
            const auto sig_range = t.blob(t.get(10, row, 2));
            std::vector<uint8_t> sig_bytes(core.image.bytes.begin() + sig_range.offset,
                                           core.image.bytes.begin() + sig_range.offset + sig_range.size);
            uint32_t td = 0;
            if (ps.take({0x15, 0x12}) && ps.type_def(td)) {
                if (td == func1_type && ps.end({1, 0x13, 0}) && ins.op == 0x6fu &&
                    name == "Invoke" && sig_bytes == std::vector<uint8_t>{0x20, 0, 0x13, 0}) {
                    st.pop(Slot::Factory);
                    st.push(Slot::Payload, max_stack);
                    edge.op = Op::FactoryInvoke;
                    return;
                }
                if (td == lazy1_type && ps.end({1, 0x13, 0}) && ins.op == 0x28u) {
                    const uint32_t target_tok = lazy_detail::find_core_method(core, lazy1_type, name, sig_bytes);
                    const uint32_t callee = bind_method(target_tok);
                    std::vector<Slot> cp;
                    Slot cr = Slot::Int;
                    bool chr = false;
                    method_slots(lazy_detail::core_method(core, target_tok), cp, cr, chr);
                    for (auto it = cp.rbegin(); it != cp.rend(); ++it) st.pop(*it);
                    if (chr) st.push(cr, max_stack);
                    edge.op = Op::CoreCall;
                    edge.target = callee;
                    return;
                }
            }
            lazy_detail::fail_lazy("unsupported MemberRef call in lazy");
        }

        // Direct MethodDef calls (06) in CoreLib
        require((ins.operand >> 24) == 6u, "expected MethodDef call in lazy");
        const auto& target = lazy_detail::core_method(core, ins.operand, true);
        const uint32_t towner = core.owners.at(ins.operand);
        Shape tsig(core, {target.signature_offset, target.signature_size});

        // Object..ctor (1-byte ret IL)
        if (towner == object_type && target.name == ".ctor" && ins.op == 0x28u &&
            tsig.end({0x20, 0, 1}) && target.il_size == 1 && core.image.bytes[target.il_offset] == 0x2a) {
            st.pop(Slot::Object);
            edge.op = Op::ObjectCtor;
            edge.service = &target;
            return;
        }

        // System.SR::get_Lazy_* -> recursive CoreCall!
        if (towner == sr_type && ins.op == 0x28u && target.name.rfind("get_Lazy_", 0) == 0 &&
            tsig.end({0, 0, 0x0e})) {
            const uint32_t callee = bind_method(ins.operand);
            st.push(Slot::String, max_stack);
            edge.op = Op::CoreCall;
            edge.target = callee;
            return;
        }

        // System.SR::GetResourceString(string) -> CoreLib resource lookup
        if (towner == sr_type && ins.op == 0x28u && target.name == "GetResourceString" &&
            tsig.end({0, 1, 0x0e, 0x0e})) {
            st.pop(Slot::String);
            st.push(Slot::String, max_stack);
            edge.op = Op::SRGetResource;
            edge.service = &target;
            return;
        }

        // Exception constructors (newobj)
        if (ins.op == 0x73u) {
            if (towner == helper_type && target.name == ".ctor") {
                const uint32_t callee = bind_method(ins.operand);
                std::vector<Slot> cp;
                Slot cr = Slot::Int;
                bool chr = false;
                method_slots(target, cp, cr, chr);
                require(!cp.empty() && cp.front() == Slot::Helper && !chr, "invalid LazyHelper..ctor");
                for (size_t i = cp.size(); i-- > 1;) st.pop(cp[i]);
                st.push(Slot::Helper, max_stack);
                edge.op = Op::CoreNewHelper;
                edge.target = callee;
                return;
            }
            if (towner == arg_null_type && target.name == ".ctor" && tsig.end({0x20, 1, 1, 0x0e})) {
                st.pop(Slot::String);
                st.push(Slot::Exception, max_stack);
                edge.op = Op::NewArgNull;
                edge.service = &target;
                return;
            }
            if (towner == arg_range_type && target.name == ".ctor" && tsig.end({0x20, 2, 1, 0x0e, 0x0e})) {
                st.pop(Slot::String);
                st.pop(Slot::String);
                st.push(Slot::Exception, max_stack);
                edge.op = Op::NewArgOutOfRange;
                edge.service = &target;
                return;
            }
            if (towner == invalid_op_type && target.name == ".ctor" && tsig.end({0x20, 1, 1, 0x0e})) {
                st.pop(Slot::String);
                st.push(Slot::Exception, max_stack);
                edge.op = Op::NewInvalidOp;
                edge.service = &target;
                return;
            }
            if (towner == missing_member_type && target.name == ".ctor" && tsig.end({0x20, 1, 1, 0x0e})) {
                st.pop(Slot::String);
                st.push(Slot::Exception, max_stack);
                edge.op = Op::NewMissingMember;
                edge.service = &target;
                return;
            }
            uint32_t et = 0;
            if (towner == dispatch_type && target.name == ".ctor" &&
                tsig.take({0x20, 1, 1, 0x12}) && tsig.type_def(et) && et == exception_type && tsig.end()) {
                st.pop(Slot::Exception);
                st.push(Slot::Dispatch, max_stack);
                edge.op = Op::DispatchCtor;
                edge.service = &target;
                return;
            }
            lazy_detail::fail_lazy("unsupported newobj in CoreLib lazy body");
        }

        // LazyHelper methods -> recursive CoreCall!
        if (towner == helper_type && (ins.op == 0x28u || ins.op == 0x6fu)) {
            if (target.name == "Create") graph.bodies_[body_index].needs_helper_cctor = true;
            const uint32_t callee = bind_method(ins.operand);
            std::vector<Slot> cp;
            Slot cr = Slot::Int;
            bool chr = false;
            method_slots(target, cp, cr, chr);
            for (auto it = cp.rbegin(); it != cp.rend(); ++it) st.pop(*it);
            if (chr) st.push(cr, max_stack);
            edge.op = Op::CoreCall;
            edge.target = callee;
            return;
        }

        // ArgumentNullException::ThrowIfNull / Throw -> recursive CoreCall!
        if (towner == arg_null_type && ins.op == 0x28u &&
            ((target.name == "ThrowIfNull" && tsig.end({0, 2, 1, 0x1c, 0x0e})) ||
             (target.name == "Throw" && tsig.end({0, 1, 1, 0x0e})))) {
            const uint32_t callee = bind_method(ins.operand);
            std::vector<Slot> cp;
            Slot cr = Slot::Int;
            bool chr = false;
            method_slots(target, cp, cr, chr);
            for (auto it = cp.rbegin(); it != cp.rend(); ++it) st.pop(*it);
            edge.op = Op::CoreCall;
            edge.target = callee;
            return;
        }

        // ExceptionDispatchInfo::Capture / Throw -> recursive CoreCall!
        if (towner == dispatch_type) {
            uint32_t dt = 0, et = 0;
            if ((ins.op == 0x28u && target.name == "Capture" &&
                 tsig.take({0, 1, 0x12}) && tsig.type_def(dt) && dt == dispatch_type &&
                 tsig.take({0x12}) && tsig.type_def(et) && et == exception_type && tsig.end()) ||
                (ins.op == 0x6fu && target.name == "Throw" && tsig.end({0x20, 0, 1}))) {
                const uint32_t callee = bind_method(ins.operand);
                std::vector<Slot> cp;
                Slot cr = Slot::Int;
                bool chr = false;
                method_slots(target, cp, cr, chr);
                for (auto it = cp.rbegin(); it != cp.rend(); ++it) st.pop(*it);
                if (chr) st.push(cr, max_stack);
                edge.op = Op::CoreCall;
                edge.target = callee;
                return;
            }
        }

        // Exception::RestoreDispatchState(in DispatchState)
        if (towner == exception_type && ins.op == 0x6fu && target.name == "RestoreDispatchState") {
            uint32_t dst = 0;
            if (tsig.take({0x20, 1, 1, 0x10, 0x11}) && tsig.type_def(dst) &&
                dst == dispatch_state_type && tsig.end()) {
                st.pop(Slot::DispatchStateAddr);
                st.pop(Slot::Exception);
                edge.op = Op::DispatchRestore;
                edge.service = &target;
                return;
            }
        }

        // Monitor::Enter / Exit (recursive CoreCall) and Monitor internal leaves
        if (towner == monitor_type && ins.op == 0x28u) {
            if ((target.name == "Enter" && tsig.end({0, 2, 1, 0x1c, 0x10, 2})) ||
                (target.name == "Exit" && tsig.end({0, 1, 1, 0x1c}))) {
                const uint32_t callee = bind_method(ins.operand);
                std::vector<Slot> cp;
                Slot cr = Slot::Int;
                bool chr = false;
                method_slots(target, cp, cr, chr);
                for (auto it = cp.rbegin(); it != cp.rend(); ++it) st.pop(*it);
                edge.op = Op::CoreCall;
                edge.target = callee;
                return;
            }
            if (target.name == "TryEnter_FastPath" && target.impl_flags == 0x1000u && !target.il_size &&
                tsig.end({0, 1, 2, 0x1c})) {
                st.pop(Slot::Object);
                st.push(Slot::Int, max_stack);
                edge.op = Op::MonitorTryFast;
                edge.service = &target;
                return;
            }
            uint32_t la = 0;
            if (target.name == "Exit_FastPath" && target.impl_flags == 0x1000u && !target.il_size &&
                tsig.take({0, 1, 0x11}) && tsig.type_def(la) && la == leave_action_type && tsig.end({0x1c})) {
                st.pop(Slot::Object);
                st.push(Slot::Int, max_stack);
                edge.op = Op::MonitorExitFast;
                edge.service = &target;
                return;
            }
            if (target.name == "ThrowLockTakenException" && tsig.end({0, 0, 1})) {
                edge.op = Op::MonitorThrowLock;
                edge.service = &target;
                return;
            }
            if (target.name == "Enter_Slowpath" && tsig.end({0, 1, 1, 0x1c})) {
                st.pop(Slot::Object);
                edge.op = Op::MonitorEnterSlow;
                edge.service = &target;
                return;
            }
            if (target.name == "Exit_Slowpath" &&
                tsig.take({0, 2, 1, 0x11}) && tsig.type_def(la) && la == leave_action_type && tsig.end({0x1c})) {
                st.pop(Slot::Object);
                st.pop(Slot::Int);
                edge.op = Op::MonitorExitSlow;
                edge.service = &target;
                return;
            }
        }

        // SpinWait::SpinOnce()
        if (towner == spinwait_type && ins.op == 0x28u && target.name == "SpinOnce" &&
            tsig.end({0x20, 0, 1})) {
            st.pop(Slot::SpinAddr);
            edge.op = Op::SpinWaitOnce;
            edge.service = &target;
            return;
        }

        lazy_detail::fail_lazy("unsupported CoreLib callee in lazy graph");
    }
};

LinkedLazy::LinkedLazy(const Module& core, uint32_t lazy1_type, uint32_t lazy2_type, uint32_t helper_type,
                       uint32_t entry_method, const Call& call, const Module& caller)
    : core_(core),
      binding_(call),
      payload_type_(lazy_payload_type(caller, call.owner.token)),
      storage_tag_(lazy_storage_tag(call.owner.token)),
      payload_value_type_(lazy_is_value_type(caller, call.owner.token)),
      is_ctor_(lazy_detail::core_method(core, entry_method).name == ".ctor") {
    lazy_detail::require(payload_type_.kind != Kind::Void, "invalid lazy payload type");
    Binder binder{*this, core, lazy1_type, lazy2_type, helper_type};
    binder.validate_core_types();
    helper_cctor_index_ = binder.bind_method(lazy_detail::find_core_cctor(core, helper_type));
    entry_index_ = binder.bind_method(entry_method);

    // Discover caller-module parameterless .ctor and ToString overrides for T.
    const uint32_t tok = binding_.owner.token;
    if ((tok >> 24) == 2u) {
        if (payload_value_type_) {
            type_names_.emplace(tok, lazy_detail::full_type_name(caller, tok));
            if (const uint32_t ov = lazy_detail::find_tostring_override(caller, tok))
                tostring_overrides_.emplace(tok, ov);
        } else {
            default_ctor_ = lazy_detail::find_public_parameterless_ctor(caller, tok);
            for (const auto& [cid, cls] : caller.classes) {
                if ((cid >> 24) != 2u || cls.value_type || cls.generic || cls.is_interface || cls.delegate)
                    continue;
                if (!lazy_detail::derives_from_local(caller, cid, tok)) continue;
                type_names_.emplace(cid, lazy_detail::full_type_name(caller, cid));
                if (const uint32_t ov = lazy_detail::find_tostring_override(caller, cid))
                    tostring_overrides_.emplace(cid, ov);
            }
        }
    } else if (tok == 28u) {
        for (const auto& [cid, cls] : caller.classes) {
            if ((cid >> 24) != 2u || cls.value_type || cls.generic || cls.is_interface || cls.delegate)
                continue;
            type_names_.emplace(cid, lazy_detail::full_type_name(caller, cid));
            if (const uint32_t ov = lazy_detail::find_tostring_override(caller, cid))
                tostring_overrides_.emplace(cid, ov);
        }
    }
}

}  // namespace novaclr::vm::typed
