#include "vm/typed/linked_path.h"

#include "interp/arithmetic.h"
#include "metadata/generic_constraints.h"
#include "metadata/type_spec.h"
#include "metadata/user_string.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/char_span.h"
#include "vm/typed/linked_byte_move.h"
#include "vm/typed/linked_span.h"
#include "vm/typed/linked_string_construction.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <array>
#include <deque>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {
namespace path_il {

constexpr uint32_t mask = 0x00ffffffu;
constexpr uint8_t tag_join_state = 0xfeu;
constexpr uint8_t tag_string_ref = 14u;
constexpr uint8_t tag_char = 3u;
constexpr uint8_t tag_i16 = 6u;

inline void require(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

inline bool span_sig(Shape& s, bool writable = false, uint8_t element = 3) {
    return s.take({0x15, 0x11}) && s.runtime(writable ? "Span`1" : "ReadOnlySpan`1") && s.take({1, element});
}

enum class EdgeKind : uint8_t {
    None,
    Dead,
    Body,
    ConstructBody,
    DelegateInvoke,
    Memmove,
    FastAllocate,
    NewStringFromSpan,
    ResourceLookup,
    IsKnownConstant,
    IsBitwiseEquatable,
    IsReferenceOrContains,
    HardwareUnavailable,
    GetArrayDataRef,
    UnsafeAdd,
    UnsafeAs,
    UnsafeBitCast,
    TypeFromHandle,
    TypeIsValueType,
    RuntimeHandleOf,
    RuntimeHandleToIntPtr,
    PoolGetShared,
    PoolRent,
    PoolReturn,
    DelegateCtor,
    ObjectCtor,
    ThrowHelperOutOfRange,
    ThrowHelperOutOfRangeArg,
    ThrowHelperNullArg,
    ThrowHelperIndexOutOfRange,
    ThrowHelperDestTooShort,
};

enum class FieldKind : uint8_t {
    None,
    StringEmpty,
    StringLength,
    StringFirstChar,
    SpanRef,
    SpanLen,
    RosRef,
    RosLen,
    PathDirSep,
    VsbArray,
    VsbChars,
    VsbPos,
    JoinPtr1, JoinPtr2, JoinPtr3, JoinPtr4,
    JoinSep1, JoinSep2, JoinSep3,
    ClosureInstance,
    ClosureCachedAction,
    TypeHandleAddr,
    RuntimeTypeHandleType,
    ExceptionMessage,
    ExceptionXcode,
    ExceptionHResult,
    ArgumentParamName,
};

enum class TypeKind : uint8_t {
    None,
    Char,
    Byte,
    Int16,
    String,
    RuntimeType,
    ReadOnlyCharSpan,
    ReadOnlyStringSpan,
    CharSpan,
    ValueStringBuilder,
    JoinInternalState,
    TypeVar0,
    MethodVar0,
    MethodVar1,
};

struct Body;

struct Edge {
    EdgeKind kind = EdgeKind::None;
    FieldKind field = FieldKind::None;
    TypeKind type = TypeKind::None;
    const Method* callee = nullptr;
    size_t child = 0;
    uint32_t literal_index = 0; // 1-based index into Graph::literals
    int32_t extra = 0;          // elem width or Unsafe.Add variant
};

struct Body {
    Function function;
    uint8_t elem_tag = 0;
    std::vector<Edge> edges;
    bool complete = false;
};

struct Types {
    uint32_t path = 0;
    uint32_t path_internal = 0;
    uint32_t join_state = 0;
    uint32_t closure = 0;
    uint32_t string_type = 0;
    uint32_t ros = 0;
    uint32_t span = 0;
    uint32_t vsb = 0;
    uint32_t memory_ext = 0;
    uint32_t span_helpers = 0;
    uint32_t dont_negate = 0;
    uint32_t inegator = 0;
    uint32_t buffer = 0;
    uint32_t math = 0;
    uint32_t sr = 0;
    uint32_t throw_helper = 0;
    uint32_t exception_arg = 0;
    uint32_t arg_null = 0;
    uint32_t arg_range = 0;
    uint32_t arg_ex = 0;
    uint32_t index_ex = 0;
    uint32_t sys_ex = 0;
    uint32_t ex = 0;
    uint32_t object = 0;
    uint32_t value_type = 0;
    uint32_t char_type = 0;
    uint32_t byte_type = 0;
    uint32_t i16_type = 0;
    uint32_t i32_type = 0;
    uint32_t type_class = 0;
    uint32_t runtime_type = 0;
    uint32_t runtime_handle = 0;
    uint32_t unsafe_type = 0;
    uint32_t runtime_helpers = 0;
    uint32_t type_handle = 0;
    uint32_t method_table = 0;
    uint32_t memory_marshal = 0;
    uint32_t span_action = 0;
    uint32_t array_pool = 0;
    uint32_t vector128 = 0;
    uint32_t ieq_ops = 0;
    uint32_t inumber_base = 0;
};

struct Fields {
    uint32_t string_empty = 0;
    uint32_t string_length = 0;
    uint32_t string_first_char = 0;
    uint32_t ros_ref = 0;
    uint32_t ros_len = 0;
    uint32_t span_ref = 0;
    uint32_t span_len = 0;
    uint32_t path_dir_sep = 0;
    uint32_t vsb_array = 0;
    uint32_t vsb_chars = 0;
    uint32_t vsb_pos = 0;
    uint32_t join_ptr[4]{};
    uint32_t join_sep[3]{};
    uint32_t closure_inst = 0;
    uint32_t closure_action = 0;
    uint32_t type_handle_addr = 0;
    uint32_t runtime_handle_type = 0;
    uint32_t ex_message = 0;
    uint32_t ex_xcode = 0;
    uint32_t ex_hresult = 0;
    uint32_t arg_param_name = 0;
};

struct Graph {
    const Module& core;
    LinkedPath::Request request;
    Types types{};
    Fields fields{};
    char16_t dir_sep = u'\\';
    const Method* i16_eq = nullptr;
    const Method* dont_negate_bool = nullptr;
    const Method* join_lambda = nullptr;
    const Method* memmove_method = nullptr;
    const Method* pool_shared_method = nullptr;
    const Method* pool_rent_method = nullptr;
    const Method* pool_return_method = nullptr;
    std::unique_ptr<LinkedByteMove> byte_move;
    std::unique_ptr<LinkedInterpolation> pool_bridge;
    bool uses_pool = false;
    std::deque<Body> bodies;
    std::map<std::pair<uint32_t, uint8_t>, size_t> index;
    std::vector<std::u16string> literals;
    size_t bytes = 0;

    static bool blob_eq(const Module& mod, uint32_t table, uint32_t row, uint32_t col,
                        const std::vector<uint8_t>& expected) {
        const auto r = mod.tables.blob(mod.tables.get(table, row, col));
        return r.size == expected.size() &&
               std::equal(expected.begin(), expected.end(), mod.image.bytes.data() + r.offset);
    }

    static void append_coded(std::vector<uint8_t>& out, uint32_t type_def) {
        const auto coded = (type_def & mask) << 2;
        if (coded < 0x80) out.push_back(static_cast<uint8_t>(coded));
        else if (coded < 0x4000) {
            out.push_back(static_cast<uint8_t>(0x80 | (coded >> 8)));
            out.push_back(static_cast<uint8_t>(coded));
        } else {
            out.push_back(static_cast<uint8_t>(0xc0 | (coded >> 24)));
            out.push_back(static_cast<uint8_t>(coded >> 16));
            out.push_back(static_cast<uint8_t>(coded >> 8));
            out.push_back(static_cast<uint8_t>(coded));
        }
    }

    uint32_t find_field(uint32_t owner_tok, std::string_view name, uint32_t flags,
                        const std::vector<uint8_t>& sig) const {
        const auto& t = core.tables;
        const auto row = owner_tok & mask;
        const auto first = t.get(2, row, 4);
        const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
        uint32_t found = 0;
        for (auto i = first; i < end; ++i) {
            if (t.string(t.get(4, i, 1)) != name) continue;
            require(!found && t.get(4, i, 0) == flags && blob_eq(core, 4, i, 2, sig),
                    "invalid path field declaration");
            found = 0x04000000u | i;
        }
        require(found != 0, "missing path field declaration");
        return found;
    }

    const Method& find_method(uint32_t owner_tok, std::string_view name,
                              const std::vector<uint8_t>& sig) const {
        const auto& t = core.tables;
        const auto row = owner_tok & mask;
        const auto first = t.get(2, row, 5);
        const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
        const Method* found = nullptr;
        for (auto i = first; i < end; ++i) {
            const auto& m = core.image.methods.at(i - 1);
            if (m.name != name || !blob_eq(core, 6, i, 4, sig)) continue;
            require(!found && core.owners.at(m.token) == owner_tok, "ambiguous path method");
            found = &m;
        }
        require(found != nullptr, "missing path method");
        return *found;
    }

    const Method& method_def(uint32_t token) const {
        const auto row = token & mask;
        require((token >> 24) == 6 && row && row <= core.image.methods.size(), "invalid path MethodDef");
        const auto& m = core.image.methods[row - 1];
        const auto& t = core.tables;
        const auto sig = t.blob(t.get(6, row, 4));
        require(m.token == token && t.get(6, row, 0) == m.rva && t.get(6, row, 1) == m.impl_flags &&
                t.get(6, row, 2) == m.flags && t.string(t.get(6, row, 3)) == m.name &&
                sig.offset == m.signature_offset && sig.size == m.signature_size,
                "path MethodDef metadata mismatch");
        return m;
    }

    void resolve_types() {
        const auto& t = core.tables;
        const auto set_once = [](uint32_t& slot, uint32_t tok) {
            require(!slot, "ambiguous CoreLib path type");
            slot = tok;
        };
        for (const auto& [tok, cls] : core.classes) {
            if (cls.enclosing) continue;
            const auto row = tok & mask;
            const auto ns = t.string(t.get(2, row, 2));
            const auto name = t.string(t.get(2, row, 1));
            if (ns == "System.IO") {
                if (name == "Path") set_once(types.path, tok);
                else if (name == "PathInternal") set_once(types.path_internal, tok);
            } else if (ns == "System") {
                if (name == "String") set_once(types.string_type, tok);
                else if (name == "ReadOnlySpan`1") set_once(types.ros, tok);
                else if (name == "Span`1") set_once(types.span, tok);
                else if (name == "MemoryExtensions") set_once(types.memory_ext, tok);
                else if (name == "SpanHelpers") set_once(types.span_helpers, tok);
                else if (name == "Buffer") set_once(types.buffer, tok);
                else if (name == "Math") set_once(types.math, tok);
                else if (name == "SR") set_once(types.sr, tok);
                else if (name == "ThrowHelper") set_once(types.throw_helper, tok);
                else if (name == "ExceptionArgument") set_once(types.exception_arg, tok);
                else if (name == "ArgumentNullException") set_once(types.arg_null, tok);
                else if (name == "ArgumentOutOfRangeException") set_once(types.arg_range, tok);
                else if (name == "ArgumentException") set_once(types.arg_ex, tok);
                else if (name == "IndexOutOfRangeException") set_once(types.index_ex, tok);
                else if (name == "SystemException") set_once(types.sys_ex, tok);
                else if (name == "Exception") set_once(types.ex, tok);
                else if (name == "Object") set_once(types.object, tok);
                else if (name == "ValueType") set_once(types.value_type, tok);
                else if (name == "Char") set_once(types.char_type, tok);
                else if (name == "Byte") set_once(types.byte_type, tok);
                else if (name == "Int16") set_once(types.i16_type, tok);
                else if (name == "Int32") set_once(types.i32_type, tok);
                else if (name == "Type") set_once(types.type_class, tok);
                else if (name == "RuntimeType") set_once(types.runtime_type, tok);
                else if (name == "RuntimeTypeHandle") set_once(types.runtime_handle, tok);
            } else if (ns == "System.Text") {
                if (name == "ValueStringBuilder") set_once(types.vsb, tok);
            } else if (ns == "System.Runtime.CompilerServices") {
                if (name == "Unsafe") set_once(types.unsafe_type, tok);
                else if (name == "RuntimeHelpers") set_once(types.runtime_helpers, tok);
                else if (name == "TypeHandle") set_once(types.type_handle, tok);
                else if (name == "MethodTable") set_once(types.method_table, tok);
            } else if (ns == "System.Runtime.InteropServices") {
                if (name == "MemoryMarshal") set_once(types.memory_marshal, tok);
            } else if (ns == "System.Buffers") {
                if (name == "SpanAction`2") set_once(types.span_action, tok);
                else if (name == "ArrayPool`1") set_once(types.array_pool, tok);
            } else if (ns == "System.Runtime.Intrinsics") {
                if (name == "Vector128") set_once(types.vector128, tok);
            } else if (ns == "System.Numerics") {
                if (name == "IEqualityOperators`3") set_once(types.ieq_ops, tok);
                else if (name == "INumberBase`1") set_once(types.inumber_base, tok);
            }
        }
        require(types.path && types.path_internal && types.string_type && types.ros && types.span &&
                types.vsb && types.memory_ext && types.span_helpers && types.buffer && types.math &&
                types.sr && types.throw_helper && types.exception_arg && types.arg_null &&
                types.arg_range && types.arg_ex && types.index_ex && types.sys_ex && types.ex &&
                types.object && types.value_type && types.char_type && types.byte_type &&
                types.i16_type && types.i32_type && types.type_class && types.runtime_type &&
                types.runtime_handle && types.unsafe_type && types.runtime_helpers &&
                types.type_handle && types.method_table && types.memory_marshal &&
                types.span_action && types.array_pool && types.vector128 && types.ieq_ops &&
                types.inumber_base, "missing required CoreLib path type");

        for (const auto& [tok, cls] : core.classes) {
            if (!cls.enclosing) continue;
            const auto row = tok & mask;
            const auto name = t.string(t.get(2, row, 1));
            if (cls.enclosing == types.path) {
                if (name == "JoinInternalState") set_once(types.join_state, tok);
                else if (name == "<>c") set_once(types.closure, tok);
            } else if (cls.enclosing == types.span_helpers) {
                if (name == "DontNegate`1") set_once(types.dont_negate, tok);
                else if (name == "INegator`1") set_once(types.inegator, tok);
            }
        }
        require(types.join_state && types.closure && types.dont_negate && types.inegator,
                "missing nested CoreLib path type");

        // Verify class hierarchies and sealing.
        const auto check_base = [&](uint32_t tok, uint32_t expected_base) {
            require(core.classes.at(tok).base == expected_base, "invalid CoreLib path hierarchy");
        };
        check_base(types.path, types.object);
        check_base(types.path_internal, types.object);
        check_base(types.string_type, types.object);
        check_base(types.ros, types.value_type);
        check_base(types.span, types.value_type);
        check_base(types.vsb, types.value_type);
        check_base(types.join_state, types.value_type);
        check_base(types.closure, types.object);
        check_base(types.arg_null, types.arg_ex);
        check_base(types.arg_range, types.arg_ex);
        check_base(types.arg_ex, types.sys_ex);
        check_base(types.index_ex, types.sys_ex);
        check_base(types.sys_ex, types.ex);
        check_base(types.ex, types.object);
        require(core.classes.at(types.ros).generic && core.classes.at(types.span).generic &&
                core.classes.at(types.string_type).sealed && !core.classes.at(types.string_type).generic,
                "invalid CoreLib span/string attributes");
    }

    void resolve_fields_and_operators() {
        fields.string_empty = find_field(types.string_type, "Empty", 0x36, {6, 14});
        fields.string_length = find_field(types.string_type, "_stringLength", 0xa1, {6, 8});
        fields.string_first_char = find_field(types.string_type, "_firstChar", 0x81, {6, 3});
        fields.ros_ref = find_field(types.ros, "_reference", 0x23, {6, 0x10, 0x13, 0});
        fields.ros_len = find_field(types.ros, "_length", 0x21, {6, 8});
        fields.span_ref = find_field(types.span, "_reference", 0x23, {6, 0x10, 0x13, 0});
        fields.span_len = find_field(types.span, "_length", 0x21, {6, 8});
        fields.path_dir_sep = find_field(types.path, "DirectorySeparatorChar", 0x36, {6, 3});

        std::vector<uint8_t> char_span_fld{6, 0x15, 0x11};
        append_coded(char_span_fld, types.span);
        char_span_fld.insert(char_span_fld.end(), {1, 3});
        fields.vsb_array = find_field(types.vsb, "_arrayToReturnToPool", 0x01, {6, 0x1d, 3});
        fields.vsb_chars = find_field(types.vsb, "_chars", 0x01, char_span_fld);
        fields.vsb_pos = find_field(types.vsb, "_pos", 0x01, {6, 8});

        static constexpr const char* ptr_names[4] = {
            "ReadOnlySpanPtr1", "ReadOnlySpanPtr2", "ReadOnlySpanPtr3", "ReadOnlySpanPtr4"
        };
        static constexpr const char* sep_names[3] = {
            "NeedSeparator1", "NeedSeparator2", "NeedSeparator3"
        };
        for (int i = 0; i < 4; ++i)
            fields.join_ptr[i] = find_field(types.join_state, ptr_names[i], 0x06, {6, 0x18});
        for (int i = 0; i < 3; ++i)
            fields.join_sep[i] = find_field(types.join_state, sep_names[i], 0x06, {6, 0x05});

        std::vector<uint8_t> closure_fld{6, 0x12};
        append_coded(closure_fld, types.closure);
        fields.closure_inst = find_field(types.closure, "<>9", 0x36, closure_fld);
        std::vector<uint8_t> action_fld{6, 0x15, 0x12};
        append_coded(action_fld, types.span_action);
        action_fld.insert(action_fld.end(), {2, 3, 0x11});
        append_coded(action_fld, types.join_state);
        fields.closure_action = find_field(types.closure, "<>9__42_0", 0x16, action_fld);

        fields.type_handle_addr = find_field(types.type_handle, "m_asTAddr", 0x21, {6, 0x0f, 1});
        std::vector<uint8_t> rt_fld{6, 0x12};
        append_coded(rt_fld, types.runtime_type);
        fields.runtime_handle_type = find_field(types.runtime_handle, "m_type", 0x03, rt_fld);
        fields.ex_message = find_field(types.ex, "_message", 0x03, {6, 14});
        fields.ex_xcode = find_field(types.ex, "_xcode", 0x21, {6, 8});
        fields.ex_hresult = find_field(types.ex, "_HResult", 0x01, {6, 8});
        fields.arg_param_name = find_field(types.arg_ex, "_paramName", 0x21, {6, 14});

        // Verify Path::.cctor initializes DirectorySeparatorChar directly.
        {
            const auto& cctor = find_method(types.path, ".cctor", {0, 0, 1});
            Function fn;
            fn.method = &cctor;
            fn.origin = &core.image;
            fn.owner = types.path;
            decode(core, fn);
            require(fn.code.size() >= 3 && fn.code[0].op >= 0x15 && fn.code[0].op <= 0x20 &&
                    fn.code[0].operand <= 0xffff && fn.code[1].op == 0x80 &&
                    fn.code[1].operand == fields.path_dir_sep && fn.code.back().op == 0x2a,
                    "invalid Path static initializer");
            dir_sep = static_cast<char16_t>(fn.code[0].operand);
        }

        // Verify Path+<>c::.cctor initializes <>9 to a fresh stateless <>c instance.
        {
            const auto& cctor = find_method(types.closure, ".cctor", {0, 0, 1});
            const auto& ctor = find_method(types.closure, ".ctor", {0x20, 0, 1});
            Function fn;
            fn.method = &cctor;
            fn.origin = &core.image;
            fn.owner = types.closure;
            decode(core, fn);
            require(fn.code.size() == 3 && fn.code[0].op == 0x73 && fn.code[0].operand == ctor.token &&
                    fn.code[1].op == 0x80 && fn.code[1].operand == fields.closure_inst &&
                    fn.code[2].op == 0x2a, "invalid Path closure static initializer");
            const auto& t = core.tables;
            const auto row = types.closure & mask;
            const auto start = t.get(2, row, 4);
            const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
            for (auto i = start; i < end; ++i)
                require((t.get(4, i, 0) & 0x10u) != 0, "unexpected Path closure instance field");
        }

        // Resolve Int16::IEqualityOperators<short,short,bool>.op_Equality via MethodImpl.
        const auto& t = core.tables;
        for (uint32_t i = 1; i <= t.count(25); ++i) {
            const auto owner_rid = t.get(25, i, 0);
            const auto decl = t.get(25, i, 2);
            const auto body = t.get(25, i, 1);
            if (!(decl & 1u) || (body & 1u)) continue;
            if ((0x02000000u | owner_rid) == types.i16_type &&
                t.string(t.get(10, decl >> 1, 1)) == "op_Equality" &&
                blob_eq(core, 6, body >> 1, 4, {0, 2, 2, 6, 6})) {
                require(!i16_eq, "ambiguous Int16 equality operator");
                i16_eq = &method_def(0x06000000u | (body >> 1));
            }
        }
        dont_negate_bool = &find_method(types.dont_negate, "NegateIfNeeded", {0, 1, 2, 2});
        require(i16_eq != nullptr && dont_negate_bool != nullptr, "missing scalar search operators");

        // Resolve Path+<>c::<JoinInternal>b__42_0.
        std::vector<uint8_t> lambda_sig{0x20, 2, 1, 0x15, 0x11};
        append_coded(lambda_sig, types.span);
        lambda_sig.insert(lambda_sig.end(), {1, 3, 0x11});
        append_coded(lambda_sig, types.join_state);
        join_lambda = &find_method(types.closure, "<JoinInternal>b__42_0", lambda_sig);

        // Resolve SpanHelpers::Memmove(ref byte, ref byte, nuint).
        memmove_method = &find_method(types.span_helpers, "Memmove", {0, 3, 1, 0x10, 5, 0x10, 5, 0x19});

        // Resolve ArrayPool<T> methods.
        std::vector<uint8_t> shared_sig{0, 0, 0x15, 0x12};
        append_coded(shared_sig, types.array_pool);
        shared_sig.insert(shared_sig.end(), {1, 0x13, 0});
        pool_shared_method = &find_method(types.array_pool, "get_Shared", shared_sig);
        pool_rent_method = &find_method(types.array_pool, "Rent", {0x20, 1, 0x1d, 0x13, 0, 8});
        pool_return_method = &find_method(types.array_pool, "Return", {0x20, 2, 1, 0x1d, 0x13, 0, 2});
    }

    TypeKind classify_type(uint32_t token, uint8_t elem_tag) const {
        const auto table = token >> 24;
        const auto row = token & mask;
        if (table == 2) {
            if (token == types.char_type) return TypeKind::Char;
            if (token == types.byte_type) return TypeKind::Byte;
            if (token == types.i16_type) return TypeKind::Int16;
            if (token == types.string_type) return TypeKind::String;
            if (token == types.runtime_type) return TypeKind::RuntimeType;
            if (token == types.vsb) return TypeKind::ValueStringBuilder;
            if (token == types.join_state) return TypeKind::JoinInternalState;
            return TypeKind::None;
        }
        if (table != 27 || !row || row > core.tables.count(27)) return TypeKind::None;
        const auto spec = metadata::read_type_spec(core.pe, core.tables, token, {2, 2});
        const auto& n = spec.type;
        using E = metadata::ElementType;
        if (n.kind == E::Var && n.variable == 0) return TypeKind::TypeVar0;
        if (n.kind == E::MethodVar && n.variable == 0) return TypeKind::MethodVar0;
        if (n.kind == E::MethodVar && n.variable == 1) return TypeKind::MethodVar1;
        if (n.kind == E::GenericInst && n.children.size() == 2 && n.children[0].kind == E::ValueType) {
            const auto def = n.children[0].type_token;
            const auto& arg = n.children[1];
            const uint8_t arg_tag = (arg.kind == E::Var && arg.variable == 0) ? elem_tag :
                                    static_cast<uint8_t>(arg.kind);
            if (def == types.ros) {
                if (arg_tag == tag_char) return TypeKind::ReadOnlyCharSpan;
                if (arg_tag == tag_string_ref) return TypeKind::ReadOnlyStringSpan;
            } else if (def == types.span) {
                if (arg_tag == tag_char) return TypeKind::CharSpan;
            }
        }
        return TypeKind::None;
    }

    FieldKind classify_field(uint32_t token, uint8_t elem_tag) const {
        const auto table = token >> 24;
        const auto row = token & mask;
        if (table == 4) {
            if (token == fields.string_empty) return FieldKind::StringEmpty;
            if (token == fields.string_length) return FieldKind::StringLength;
            if (token == fields.string_first_char) return FieldKind::StringFirstChar;
            if (token == fields.path_dir_sep) return FieldKind::PathDirSep;
            if (token == fields.vsb_array) return FieldKind::VsbArray;
            if (token == fields.vsb_chars) return FieldKind::VsbChars;
            if (token == fields.vsb_pos) return FieldKind::VsbPos;
            for (int i = 0; i < 4; ++i)
                if (token == fields.join_ptr[i]) return static_cast<FieldKind>(static_cast<uint8_t>(FieldKind::JoinPtr1) + i);
            for (int i = 0; i < 3; ++i)
                if (token == fields.join_sep[i]) return static_cast<FieldKind>(static_cast<uint8_t>(FieldKind::JoinSep1) + i);
            if (token == fields.closure_inst) return FieldKind::ClosureInstance;
            if (token == fields.closure_action) return FieldKind::ClosureCachedAction;
            if (token == fields.type_handle_addr) return FieldKind::TypeHandleAddr;
            if (token == fields.runtime_handle_type) return FieldKind::RuntimeTypeHandleType;
            if (token == fields.ex_message) return FieldKind::ExceptionMessage;
            if (token == fields.ex_xcode) return FieldKind::ExceptionXcode;
            if (token == fields.ex_hresult) return FieldKind::ExceptionHResult;
            if (token == fields.arg_param_name) return FieldKind::ArgumentParamName;
            return FieldKind::None;
        }
        if (table != 10 || !row || row > core.tables.count(10)) return FieldKind::None;
        const auto& t = core.tables;
        const auto parent = t.get(10, row, 0);
        if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return FieldKind::None;
        const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {1, 2});
        const auto& parts = spec.type.children;
        if (spec.type.kind != metadata::ElementType::GenericInst || parts.size() != 2 ||
            parts[0].kind != metadata::ElementType::ValueType) return FieldKind::None;
        const auto def = parts[0].type_token;
        const auto name = t.string(t.get(10, row, 1));
        const auto& arg = parts[1];
        const bool ok_arg = (arg.kind == metadata::ElementType::Var && arg.variable == 0) ||
                            (arg.kind == metadata::ElementType::MethodVar && arg.variable == 0) ||
                            static_cast<uint8_t>(arg.kind) == tag_char ||
                            static_cast<uint8_t>(arg.kind) == tag_string_ref ||
                            static_cast<uint8_t>(arg.kind) == elem_tag;
        if (!ok_arg) return FieldKind::None;
        if (def == types.ros) {
            if (name == "_reference" && blob_eq(core, 10, row, 2, {6, 0x10, 0x13, 0})) return FieldKind::RosRef;
            if (name == "_length" && blob_eq(core, 10, row, 2, {6, 8})) return FieldKind::RosLen;
        } else if (def == types.span) {
            if (name == "_reference" && blob_eq(core, 10, row, 2, {6, 0x10, 0x13, 0})) return FieldKind::SpanRef;
            if (name == "_length" && blob_eq(core, 10, row, 2, {6, 8})) return FieldKind::SpanLen;
        }
        return FieldKind::None;
    }

    static bool allows_dead(const Method& caller) {
        return (caller.type == "System.MemoryExtensions" &&
                (caller.name == "LastIndexOf" || caller.name == "LastIndexOfAny")) ||
               (caller.type == "System.SpanHelpers" &&
                (caller.name == "LastIndexOfValueType" || caller.name == "LastIndexOfAnyValueType")) ||
               (caller.type == "System.ReadOnlySpan`1" && caller.name == "ToString") ||
               (caller.type == "System.Span`1" &&
                (caller.name == "ToString" || caller.name == ".ctor")) ||
               (caller.type == "System.Buffer" && caller.name == "Memmove") ||
               (caller.type == "System.Type" && caller.name == "op_Equality");
    }

    uint8_t resolve_spec_elem(const metadata::TypeNode& node, uint8_t caller_elem) const {
        using E = metadata::ElementType;
        if (node.kind == E::Var || node.kind == E::MethodVar) return caller_elem;
        if (node.kind == E::ValueType && node.type_token == types.join_state) return tag_join_state;
        return static_cast<uint8_t>(node.kind);
    }

    const Method* resolve_generic_member(uint32_t mref, uint8_t caller_elem,
                                         uint32_t& owner_def, uint8_t& elem_out) const {
        const auto& t = core.tables;
        const auto row = mref & mask;
        if ((mref >> 24) != 10 || !row || row > t.count(10)) return nullptr;
        const auto parent = t.get(10, row, 0);
        if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return nullptr;
        const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {2, 2});
        const auto& parts = spec.type.children;
        if (spec.type.kind != metadata::ElementType::GenericInst || parts.size() < 2) return nullptr;
        owner_def = parts[0].type_token;
        const auto name = t.string(t.get(10, row, 1));
        const auto sig = t.blob(t.get(10, row, 2));
        const auto* data = core.image.bytes.data();
        if (owner_def == types.ros || owner_def == types.span) {
            elem_out = resolve_spec_elem(parts[1], caller_elem);
            if (elem_out != tag_char && elem_out != tag_string_ref) return nullptr;
        } else if (owner_def == types.array_pool) {
            elem_out = resolve_spec_elem(parts[1], caller_elem);
            if (elem_out != tag_char) return nullptr;
        } else if (owner_def == types.span_action) {
            if (parts.size() != 3 || static_cast<uint8_t>(parts[1].kind) != tag_char) return nullptr;
            elem_out = resolve_spec_elem(parts[2], caller_elem);
            if (elem_out != tag_join_state) return nullptr;
        } else {
            return nullptr;
        }
        const auto rid = owner_def & mask;
        const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        const Method* found = nullptr;
        for (auto i = t.get(2, rid, 5); i < end; ++i) {
            const auto& m = core.image.methods.at(i - 1);
            if (m.name != name || m.signature_size != sig.size ||
                !std::equal(data + sig.offset, data + sig.offset + sig.size, data + m.signature_offset))
                continue;
            require(!found, "ambiguous generic span/pool member");
            found = &m;
        }
        return found;
    }

    Edge bind_call(const Method& caller, uint8_t caller_elem, const Instruction& ins, size_t depth) {
        const auto& t = core.tables;
        const auto token = ins.operand;
        const auto table = token >> 24;
        const auto row = token & mask;

        // 1. Constrained calls: ToString on ReadOnlySpan<char>/Span<char>/ValueStringBuilder,
        //    IEqualityOperators.op_Equality on Int16, INegator.NegateIfNeeded on DontNegate<Int16>.
        if (ins.constraint) {
            const auto ckind = classify_type(ins.constraint, caller_elem);
            if (ins.op == 0x6f && table == 6) {
                const auto& decl = method_def(token);
                if (decl.type == "System.Object" && decl.name == "ToString" && decl.parameter_count == 0) {
                    const Method* target = nullptr;
                    uint8_t child_elem = 0;
                    if (ckind == TypeKind::ReadOnlyCharSpan) {
                        target = &find_method(types.ros, "ToString", {0x20, 0, 14});
                        child_elem = tag_char;
                    } else if (ckind == TypeKind::CharSpan) {
                        target = &find_method(types.span, "ToString", {0x20, 0, 14});
                        child_elem = tag_char;
                    } else if (ckind == TypeKind::ValueStringBuilder) {
                        target = &find_method(types.vsb, "ToString", {0x20, 0, 14});
                    }
                    if (target) {
                        const auto idx = build(*target, child_elem, depth + 1);
                        return {EdgeKind::Body, FieldKind::None, TypeKind::None, target, idx};
                    }
                }
            }
            if (ins.op == 0x28 && table == 10 && row && row <= t.count(10)) {
                const auto parent = t.get(10, row, 0);
                if ((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27)) {
                    const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {0, 2});
                    const auto& parts = spec.type.children;
                    const auto name = t.string(t.get(10, row, 1));
                    if (spec.type.kind == metadata::ElementType::GenericInst && !parts.empty()) {
                        if (ckind == TypeKind::MethodVar0 && caller_elem == tag_i16 &&
                            parts[0].type_token == types.ieq_ops && name == "op_Equality" &&
                            blob_eq(core, 10, row, 2, {0, 2, 0x13, 2, 0x13, 0, 0x13, 1})) {
                            const auto idx = build(*i16_eq, 0, depth + 1);
                            return {EdgeKind::Body, FieldKind::None, TypeKind::None, i16_eq, idx};
                        }
                        if (ckind == TypeKind::MethodVar1 && caller_elem == tag_i16 &&
                            parts[0].type_token == types.inegator && name == "NegateIfNeeded" &&
                            blob_eq(core, 10, row, 2, {0, 1, 2, 2})) {
                            const auto idx = build(*dont_negate_bool, 0, depth + 1);
                            return {EdgeKind::Body, FieldKind::None, TypeKind::None, dont_negate_bool, idx};
                        }
                    }
                }
            }
            if (allows_dead(caller)) return {EdgeKind::Dead};
            require(false, "unsupported constrained path call");
        }

        // 2. MethodSpec (generic method instantiation)
        if (table == 43) {
            const auto spec = metadata::read_method_spec(core.pe, t, token, {2, 2});
            if ((spec.method_token >> 24) != 6) {
                if (allows_dead(caller)) return {EdgeKind::Dead};
                require(false, "invalid path MethodSpec target");
            }
            const auto& target = method_def(spec.method_token);
            if (target.type == "System.Runtime.CompilerServices.Unsafe") {
                if (target.name == "Add") {
                    require(spec.arguments.size() == 1, "invalid Unsafe.Add spec");
                    const auto elem = resolve_spec_elem(spec.arguments[0], caller_elem);
                    const int32_t width = elem == tag_char || elem == tag_i16 ? 2 :
                                          elem == tag_string_ref ? 1 : 0;
                    if (!width) {
                        if (allows_dead(caller)) return {EdgeKind::Dead};
                        require(false, "unsupported Unsafe.Add element");
                    }
                    // Parameter 1: 0x18 (nint), 0x19 (nuint), or 0x08 (int)
                    const auto sig = t.blob(t.get(6, target.token & mask, 4));
                    const uint8_t offset_tag = core.image.bytes[sig.offset + sig.size - 1];
                    return {EdgeKind::UnsafeAdd, FieldKind::None, TypeKind::None, &target, 0, 0,
                            (width << 8) | static_cast<int32_t>(offset_tag)};
                }
                if (target.name == "As" && spec.arguments.size() == 2) {
                    const auto from = resolve_spec_elem(spec.arguments[0], caller_elem);
                    const auto to = resolve_spec_elem(spec.arguments[1], caller_elem);
                    if ((from == tag_char && (to == 5 || to == tag_i16 || to == tag_char)) ||
                        (from == tag_i16 && to == 5)) {
                        return {EdgeKind::UnsafeAs, FieldKind::None, TypeKind::None, &target, 0, 0,
                                (static_cast<int32_t>(from) << 8) | static_cast<int32_t>(to)};
                    }
                    if (allows_dead(caller)) return {EdgeKind::Dead};
                    require(false, "unsupported Unsafe.As specialization");
                }
                if (target.name == "BitCast" && spec.arguments.size() == 2) {
                    const auto from = resolve_spec_elem(spec.arguments[0], caller_elem);
                    const auto to = resolve_spec_elem(spec.arguments[1], caller_elem);
                    if (from == tag_char && to == tag_i16)
                        return {EdgeKind::UnsafeBitCast, FieldKind::None, TypeKind::None, &target};
                    if (allows_dead(caller)) return {EdgeKind::Dead};
                    require(false, "unsupported Unsafe.BitCast specialization");
                }
            }
            if (target.type == "System.Runtime.CompilerServices.RuntimeHelpers") {
                if (target.name == "IsBitwiseEquatable" && spec.arguments.size() == 1) {
                    const auto elem = resolve_spec_elem(spec.arguments[0], caller_elem);
                    require(elem == tag_char, "unexpected IsBitwiseEquatable element");
                    return {EdgeKind::IsBitwiseEquatable, FieldKind::None, TypeKind::None, &target, 0, 0, 1};
                }
                if (target.name == "IsReferenceOrContainsReferences" && spec.arguments.size() == 1) {
                    const auto elem = resolve_spec_elem(spec.arguments[0], caller_elem);
                    if (elem == tag_char)
                        return {EdgeKind::IsReferenceOrContains, FieldKind::None, TypeKind::None, &target, 0, 0, 0};
                    if (allows_dead(caller)) return {EdgeKind::Dead};
                    require(false, "unexpected IsReferenceOrContainsReferences element");
                }
            }
            if (target.type == "System.Runtime.InteropServices.MemoryMarshal") {
                if (target.name == "GetReference" && spec.arguments.size() == 1) {
                    const auto elem = resolve_spec_elem(spec.arguments[0], caller_elem);
                    require(elem == tag_char, "unsupported MemoryMarshal.GetReference element");
                    const auto idx = build(target, elem, depth + 1);
                    return {EdgeKind::Body, FieldKind::None, TypeKind::None, &target, idx};
                }
                if (target.name == "GetArrayDataReference" && spec.arguments.size() == 1) {
                    const auto elem = resolve_spec_elem(spec.arguments[0], caller_elem);
                    require(elem == tag_char || elem == tag_string_ref, "unsupported GetArrayDataReference element");
                    return {EdgeKind::GetArrayDataRef, FieldKind::None, TypeKind::None, &target, 0, 0, elem};
                }
            }
            if (target.type == "System.Runtime.CompilerServices.TypeHandle" &&
                target.name == "TypeHandleOf" && spec.arguments.size() == 1) {
                require(spec.arguments[0].kind == metadata::ElementType::String, "unexpected TypeHandleOf target");
                const auto idx = build(target, tag_string_ref, depth + 1);
                return {EdgeKind::Body, FieldKind::None, TypeKind::None, &target, idx};
            }
            if (target.type == "System.Buffer" && target.name == "Memmove" && spec.arguments.size() == 1) {
                const auto elem = resolve_spec_elem(spec.arguments[0], caller_elem);
                require(elem == tag_char, "unsupported Buffer.Memmove element");
                const auto idx = build(target, elem, depth + 1);
                return {EdgeKind::Body, FieldKind::None, TypeKind::None, &target, idx};
            }
            if (target.type == "System.MemoryExtensions" &&
                (target.name == "LastIndexOf" || target.name == "LastIndexOfAny") &&
                spec.arguments.size() == 1) {
                const auto elem = resolve_spec_elem(spec.arguments[0], caller_elem);
                require(elem == tag_char, "unsupported MemoryExtensions search element");
                const auto idx = build(target, elem, depth + 1);
                return {EdgeKind::Body, FieldKind::None, TypeKind::None, &target, idx};
            }
            if (target.type == "System.SpanHelpers" &&
                (target.name == "LastIndexOfValueType" || target.name == "LastIndexOfAnyValueType")) {
                const auto elem = resolve_spec_elem(spec.arguments[0], caller_elem);
                if (elem == tag_i16 &&
                    (spec.arguments.size() == 1 ||
                     (spec.arguments.size() == 2 &&
                      spec.arguments[1].kind == metadata::ElementType::GenericInst &&
                      spec.arguments[1].children.size() == 2 &&
                      spec.arguments[1].children[0].type_token == types.dont_negate))) {
                    const auto idx = build(target, tag_i16, depth + 1);
                    return {EdgeKind::Body, FieldKind::None, TypeKind::None, &target, idx};
                }
                if (allows_dead(caller)) return {EdgeKind::Dead};
                require(false, "unsupported SpanHelpers search specialization");
            }
            if (target.type == "System.String" && target.name == "Create" && spec.arguments.size() == 1 &&
                resolve_spec_elem(spec.arguments[0], caller_elem) == tag_join_state) {
                const auto idx = build(target, tag_join_state, depth + 1);
                return {EdgeKind::Body, FieldKind::None, TypeKind::None, &target, idx};
            }
            if (allows_dead(caller)) return {EdgeKind::Dead};
            require(false, "unsupported path MethodSpec");
        }

        // 3. MemberRef on generic type (ReadOnlySpan<T>, Span<T>, ArrayPool<char>, SpanAction<char, JoinInternalState>)
        if (table == 10) {
            uint32_t owner_def = 0;
            uint8_t child_elem = 0;
            const Method* target = resolve_generic_member(token, caller_elem, owner_def, child_elem);
            if (!target) {
                if (allows_dead(caller)) return {EdgeKind::Dead};
                require(false, "unsupported path MemberRef");
            }
            if (owner_def == types.array_pool) {
                uses_pool = true;
                if (target == pool_shared_method)
                    return {EdgeKind::PoolGetShared, FieldKind::None, TypeKind::None, target};
                if (target == pool_rent_method)
                    return {EdgeKind::PoolRent, FieldKind::None, TypeKind::None, target};
                if (target == pool_return_method)
                    return {EdgeKind::PoolReturn, FieldKind::None, TypeKind::None, target};
                require(false, "unsupported ArrayPool call");
            }
            if (owner_def == types.span_action) {
                if (target->name == ".ctor" && ins.op == 0x73)
                    return {EdgeKind::DelegateCtor, FieldKind::None, TypeKind::None, target};
                if (target->name == "Invoke" && ins.op == 0x6f) {
                    const auto idx = build(*join_lambda, 0, depth + 1);
                    return {EdgeKind::DelegateInvoke, FieldKind::None, TypeKind::None, join_lambda, idx};
                }
                require(false, "unsupported SpanAction call");
            }
            const auto idx = build(*target, child_elem, depth + 1);
            return {ins.op == 0x73 ? EdgeKind::ConstructBody : EdgeKind::Body,
                    FieldKind::None, TypeKind::None, target, idx};
        }

        // 4. Direct MethodDef
        require(table == 6, "unexpected path call token table");
        const auto& target = method_def(token);
        const auto target_owner = core.owners.at(target.token);

        // Runtime service leaves
        if (target_owner == types.string_type && target.name == "FastAllocateString" &&
            !target.rva && target.impl_flags == 0x1000 && target.parameter_count == 2) {
            return {EdgeKind::FastAllocate, FieldKind::None, TypeKind::None, &target};
        }
        if (target_owner == types.string_type && target.name == ".ctor" &&
            !target.rva && target.impl_flags == 0x1000 && target.parameter_count == 1 && ins.op == 0x73) {
            return {EdgeKind::NewStringFromSpan, FieldKind::None, TypeKind::None, &target};
        }
        if (target_owner == types.sr && target.name == "GetResourceString" && target.parameter_count == 1) {
            return {EdgeKind::ResourceLookup, FieldKind::None, TypeKind::None, &target};
        }
        if (target_owner == types.runtime_helpers && target.name == "IsKnownConstant" && target.parameter_count == 1) {
            return {EdgeKind::IsKnownConstant, FieldKind::None, TypeKind::None, &target};
        }
        if (target_owner == types.vector128 && target.name == "get_IsHardwareAccelerated") {
            return {EdgeKind::HardwareUnavailable, FieldKind::None, TypeKind::None, &target};
        }
        if (target_owner == types.type_class && target.name == "GetTypeFromHandle" && target.parameter_count == 1) {
            return {EdgeKind::TypeFromHandle, FieldKind::None, TypeKind::None, &target};
        }
        if (target_owner == types.type_class && target.name == "get_IsValueType" && target.parameter_count == 0) {
            return {EdgeKind::TypeIsValueType, FieldKind::None, TypeKind::None, &target};
        }
        if (target_owner == types.type_class && target.name == "get_TypeHandle" && target.parameter_count == 0) {
            return {EdgeKind::RuntimeHandleOf, FieldKind::None, TypeKind::None, &target};
        }
        if (target_owner == types.runtime_handle && target.name == "ToIntPtr" && target.parameter_count == 1) {
            return {EdgeKind::RuntimeHandleToIntPtr, FieldKind::None, TypeKind::None, &target};
        }
        if (target_owner == types.object && target.name == ".ctor" && target.parameter_count == 0) {
            return {EdgeKind::ObjectCtor, FieldKind::None, TypeKind::None, &target};
        }
        if (&target == memmove_method) {
            if (!byte_move) {
                byte_move = std::make_unique<LinkedByteMove>(core, target);
                bytes += byte_move->bytes();
            }
            return {EdgeKind::Memmove, FieldKind::None, TypeKind::None, &target};
        }
        if (target_owner == types.throw_helper) {
            if (target.name == "ThrowArgumentOutOfRangeException") {
                if (target.parameter_count == 0)
                    return {EdgeKind::ThrowHelperOutOfRange, FieldKind::None, TypeKind::None, &target};
                if (target.parameter_count == 1)
                    return {EdgeKind::ThrowHelperOutOfRangeArg, FieldKind::None, TypeKind::None, &target};
            }
            if (target.name == "ThrowArgumentNullException" && target.parameter_count == 1)
                return {EdgeKind::ThrowHelperNullArg, FieldKind::None, TypeKind::None, &target};
            if (target.name == "ThrowIndexOutOfRangeException" && target.parameter_count == 0)
                return {EdgeKind::ThrowHelperIndexOutOfRange, FieldKind::None, TypeKind::None, &target};
            if (target.name == "ThrowArgumentException_DestinationTooShort" && target.parameter_count == 0) {
                const auto idx = build(target, 0, depth + 1);
                return {EdgeKind::Body, FieldKind::None, TypeKind::None, &target, idx};
            }
            if (allows_dead(caller)) return {EdgeKind::Dead};
            require(false, "unsupported ThrowHelper target in path");
        }
        // Unreachable ThrowSubstringArgumentOutOfRange in String.Substring (bounds always checked by Path IL)
        if (target_owner == types.string_type && target.name == "ThrowSubstringArgumentOutOfRange") {
            return {EdgeKind::ThrowHelperOutOfRange, FieldKind::None, TypeKind::None, &target};
        }

        // Reachable managed IL targets
        const bool admissible_owner =
            target_owner == types.path || target_owner == types.path_internal ||
            target_owner == types.string_type || target_owner == types.vsb ||
            target_owner == types.memory_ext || target_owner == types.math ||
            target_owner == types.sr || target_owner == types.arg_null ||
            target_owner == types.arg_ex || target_owner == types.sys_ex ||
            target_owner == types.ex || target_owner == types.type_handle ||
            (target_owner == types.type_class && (target.name == "op_Equality" || target.name == "op_Inequality"));
        if (!admissible_owner) {
            if (allows_dead(caller)) return {EdgeKind::Dead};
            require(false, "unsupported path callee owner");
        }
        const auto idx = build(target, 0, depth + 1);
        return {ins.op == 0x73 ? EdgeKind::ConstructBody : EdgeKind::Body,
                FieldKind::None, TypeKind::None, &target, idx};
    }

    size_t build(const Method& method, uint8_t elem_tag, size_t depth) {
        require(depth < 24, "path IL binding depth exceeded");
        const auto key = std::make_pair(method.token, elem_tag);
        if (const auto it = index.find(key); it != index.end()) return it->second;
        require(bodies.size() < 96, "path IL body limit exceeded");
        const auto row = method.token & mask;
        const auto& t = core.tables;
        const auto header = core.pe.method_body(method.rva, t.offset(6, row, 0),
                                                {t.count(1), t.count(2), t.count(27)});
        require(method.rva && method.il_size && method.il_size <= 2048 && !method.has_sections &&
                !header.has_sections && header.il.offset == method.il_offset &&
                header.il.size == method.il_size && header.max_stack == method.max_stack &&
                method.max_stack <= 16 && method.local_count <= 24,
                "invalid path IL method header");

        const size_t my_index = bodies.size();
        index.emplace(key, my_index);
        bodies.emplace_back();
        auto& node = bodies[my_index];
        node.elem_tag = elem_tag;
        node.function.method = &method;
        node.function.origin = &core.image;
        node.function.owner = core.owners.at(method.token);
        decode(core, node.function);
        require(!node.function.code.empty(), "empty path IL body");
        bytes += method.il_size;
        node.edges.resize(node.function.code.size());

        const metadata::UserStringHeap user_strings(core.pe);
        const bool dead_ok = allows_dead(method);
        for (size_t i = 0; i < node.function.code.size(); ++i) {
            const auto& ins = node.function.code[i];
            require(!ins.tail && !ins.read_only && !ins.is_volatile && !ins.alignment,
                    "unsupported path IL prefix");
            auto& edge = node.edges[i];
            if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) {
                edge = bind_call(method, elem_tag, ins, depth);
            } else if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d ||
                       ins.op == 0x7e || ins.op == 0x80) {
                edge.field = classify_field(ins.operand, elem_tag);
                if (edge.field == FieldKind::None) {
                    require(dead_ok, "unsupported path field access");
                    edge.kind = EdgeKind::Dead;
                }
            } else if (ins.op == 0x72) {
                auto text = user_strings.read(ins.operand, method.il_offset + ins.il + 1, 256);
                bytes += text.size() * sizeof(char16_t);
                literals.push_back(std::move(text));
                edge.literal_index = static_cast<uint32_t>(literals.size());
            } else if (ins.op == 0xd0 || ins.op == 0xfe15 || ins.op == 0xfe1c ||
                       ins.op == 0x71 || ins.op == 0x75) {
                edge.type = classify_type(ins.operand, elem_tag);
                if (edge.type == TypeKind::None) {
                    require(dead_ok, "unsupported path type operand");
                    edge.kind = EdgeKind::Dead;
                }
            } else if (ins.op == 0xfe06) {
                require(ins.operand == join_lambda->token, "unsupported path ldftn target");
                edge.callee = join_lambda;
            }
        }
        node.complete = true;
        return my_index;
    }

    Graph(const Module& source, uint32_t declaration, const LinkedPath::Request& req)
        : core(source), request(req) {
        require(linked_core_module(core), "path requires System.Private.CoreLib");
        resolve_types();
        resolve_fields_and_operators();
        const auto& root = method_def(declaration);
        require(core.owners.at(root.token) == types.path && (root.flags & 0x17u) == 0x16u &&
                !root.calling_convention && root.parameter_count == request.signature.parameters.size(),
                "invalid System.IO.Path root declaration");
        build(root, 0, 0);
        bodies.front().function.signature = request.signature;
        if (uses_pool) {
            pool_bridge = std::make_unique<LinkedInterpolation>(core);
            bytes += pool_bridge->bytes();
        }
    }
};

}  // namespace path_il

bool LinkedPath::parse(const Module& source, uint32_t token, Request& request) {
    const auto& t = source.tables;
    const auto row = token & path_il::mask;
    if ((token >> 24) != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1 || !runtime_type(source, parent >> 3, "Path", "System.IO")) return false;
    const auto name = t.string(t.get(10, row, 1));
    Shape shape(source, t.blob(t.get(10, row, 2)));
    constexpr Type text{Kind::String}, integer{Kind::I32}, span{Kind::ReadOnlyCharSpan};
    const auto set = [&](Entry entry, Type result, std::vector<Type> params) {
        request = {entry, {result, std::move(params), false}};
        return true;
    };

    if (name == "ChangeExtension")
        return shape.end({0, 2, 14, 14, 14}) && set(Entry::ChangeExtension, text, {text, text});

    if (name == "Combine") {
        auto s = shape;
        if (s.take({0, 1, 14})) {
            if (s.end({0x1d, 14})) return set(Entry::CombineArray, text, {{Kind::StringArray}});
            if (path_il::span_sig(s, false, 14) && s.end())
                return set(Entry::CombineSpan, text, {{Kind::ReadOnlyStringSpan}});
            return false;
        }
        if (shape.end({0, 2, 14, 14, 14})) return set(Entry::Combine2, text, {text, text});
        if (shape.end({0, 3, 14, 14, 14, 14})) return set(Entry::Combine3, text, {text, text, text});
        if (shape.end({0, 4, 14, 14, 14, 14, 14})) return set(Entry::Combine4, text, {text, text, text, text});
        return false;
    }

    if (name == "Join") {
        auto s = shape;
        if (s.take({0, 1, 14})) {
            if (s.end({0x1d, 14})) return set(Entry::JoinArray, text, {{Kind::StringArray}});
            if (path_il::span_sig(s, false, 14) && s.end())
                return set(Entry::JoinSpan, text, {{Kind::ReadOnlyStringSpan}});
            return false;
        }
        if (shape.end({0, 2, 14, 14, 14})) return set(Entry::JoinString2, text, {text, text});
        if (shape.end({0, 3, 14, 14, 14, 14})) return set(Entry::JoinString3, text, {text, text, text});
        if (shape.end({0, 4, 14, 14, 14, 14, 14})) return set(Entry::JoinString4, text, {text, text, text, text});
        for (uint8_t n = 2; n <= 4; ++n) {
            auto sp = shape;
            if (!sp.take({0, n, 14})) continue;
            bool ok = true;
            for (uint8_t i = 0; i < n; ++i) ok = ok && path_il::span_sig(sp, false, 3);
            if (ok && sp.end()) {
                const auto entry = n == 2 ? Entry::JoinSpan2 : n == 3 ? Entry::JoinSpan3 : Entry::JoinSpan4;
                return set(entry, text, std::vector<Type>(n, span));
            }
        }
        return false;
    }

    if (name == "TryJoin") {
        for (uint8_t n = 2; n <= 3; ++n) {
            auto sp = shape;
            if (!sp.take({0, static_cast<uint8_t>(n + 2), 2})) continue;
            bool ok = true;
            for (uint8_t i = 0; i < n; ++i) ok = ok && path_il::span_sig(sp, false, 3);
            if (ok && path_il::span_sig(sp, true, 3) && sp.end({0x10, 8})) {
                std::vector<Type> args(n, span);
                args.push_back({Kind::CharSpan});
                args.push_back({Kind::ByRef});
                return set(n == 2 ? Entry::TryJoin2 : Entry::TryJoin3, integer, std::move(args));
            }
        }
        return false;
    }

    struct UnaryRule {
        std::string_view name;
        Entry text_entry;
        Entry span_entry;
        bool predicate;
    };
    static constexpr UnaryRule unary[] = {
        {"GetDirectoryName", Entry::GetDirectoryNameString, Entry::GetDirectoryNameSpan, false},
        {"GetExtension", Entry::GetExtensionString, Entry::GetExtensionSpan, false},
        {"GetFileName", Entry::GetFileNameString, Entry::GetFileNameSpan, false},
        {"GetFileNameWithoutExtension", Entry::GetFileNameWithoutExtensionString, Entry::GetFileNameWithoutExtensionSpan, false},
        {"GetPathRoot", Entry::GetPathRootString, Entry::GetPathRootSpan, false},
        {"TrimEndingDirectorySeparator", Entry::TrimEndingDirectorySeparatorString, Entry::TrimEndingDirectorySeparatorSpan, false},
        {"HasExtension", Entry::HasExtensionString, Entry::HasExtensionSpan, true},
        {"EndsInDirectorySeparator", Entry::EndsInDirectorySeparatorString, Entry::EndsInDirectorySeparatorSpan, true},
        {"IsPathRooted", Entry::IsPathRootedString, Entry::IsPathRootedSpan, true},
        {"IsPathFullyQualified", Entry::IsPathFullyQualifiedString, Entry::IsPathFullyQualifiedSpan, true},
    };
    for (const auto& rule : unary) {
        if (name != rule.name) continue;
        auto s = shape;
        if (!s.take({0, 1})) return false;
        if (s.end({static_cast<uint8_t>(rule.predicate ? 2 : 14), 14}))
            return set(rule.text_entry, rule.predicate ? integer : text, {text});
        if (!(rule.predicate ? s.take({2}) : path_il::span_sig(s, false, 3))) return false;
        return path_il::span_sig(s, false, 3) && s.end() &&
               set(rule.span_entry, rule.predicate ? integer : span, {span});
    }
    return false;
}

}  // namespace novaclr::vm::typed
