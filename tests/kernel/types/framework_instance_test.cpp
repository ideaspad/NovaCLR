#include "types/instantiation.h"

#include "loader/framework_input.h"
#include "types/assignability.h"
#include "types/relation_index.h"
#include "types/signature_modifiers.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::types;
using loader::FrameworkInput;
using loader::FrameworkRole;
using metadata::CliImage;
using Id = std::uint32_t;

void check(bool condition, const char* reason) {
    if (!condition) {
        throw std::runtime_error(reason);
    }
}

template<class Action>
void reject(Error expected, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) {
            return;
        }
        throw;
    }
    throw std::runtime_error("Unexpected binding success");
}

std::vector<std::uint8_t> read(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    check(size > 0 && size <= UINT32_MAX, "Invalid input length");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
    check(input.good(), "Incomplete input");
    return data;
}

Bytes bytes(const std::vector<std::uint8_t>& data) {
    return {data.data(), static_cast<Id>(data.size())};
}

// Pinned IL offsets from the independent KernelCases and CoreLib disassembly.
Id operand(InstantiationTable& table, MethodId id, Id offset, std::uint8_t opcode) {
    const auto definition = table.method(id).definition;
    const auto il = table.scope().image(definition.image).body(definition.token).il;
    check(offset < il.size && il.size - offset >= 5 && il.data[offset] == opcode,
          "Unexpected fixture instruction");
    const auto* p = il.data + offset + 1;
    return p[0] | (Id{p[1]} << 8) | (Id{p[2]} << 16) | (Id{p[3]} << 24);
}

void verify(InstantiationTable& table, Id cases, Id core) {
    const auto entry = [&](const char* name) {
        const auto token = table.scope().image(cases).resolve_i32("Nova.Tests.KernelCases", name, "i32(i32)");
        return table.entry({cases, token});
    };
    const auto call = [&](MethodId source, Id offset, std::uint8_t opcode = 0x28) {
        return table.bind_method(source, operand(table, source, offset, opcode));
    };

    const auto integer = table.primitive(8);
    const auto object = table.primitive(0x1c);
    const auto scalar = table.instance_fields(integer);
    check(integer == table.core_type("Int32") && object == table.core_type("Object") &&
          table.primitive(9) != integer && scalar.size() == 1 && table.field(scalar[0]).value == integer,
          "Primitive and nominal identities diverged");
    check(table.is_value_type(integer) && table.type(integer).definition.image == core &&
          table.base_type(integer) == table.core_type("ValueType") && table.base_type(object) == 0 &&
          !table.is_value_type(table.core_type("Enum")), "Incorrect primitive classification");
    reject(Error::BadImage, [&] { table.byref(table.byref(integer)); });
    reject(Error::BadImage, [&] { table.szarray(table.primitive(1)); });

    const auto interior = entry("Interior");
    const auto cell = table.bind_type(interior, operand(table, interior, 1, 0x8d));
    const auto constructor = call(interior, 0x0d, 0x73);
    const auto node = table.method(constructor).owner;
    check(table.this_type(cell) == table.byref(cell) && table.this_type(node) == node &&
          table.base_type(node) == object && table.method(call(constructor, 1)).owner == object,
          "Incorrect constructor or receiver binding");
    const auto value = table.bind_field(interior, operand(table, interior, 0x19, 0x7d));
    const auto address = table.bind_field(interior, operand(table, interior, 0x24, 0x7c));
    check(value == address && table.field(value).value == node &&
          table.instance_fields(cell) == std::vector<FieldId>{value}, "Cell field substitution failed");
    const auto helper = call(interior, 0x29);
    const auto collect = call(helper, 0);
    const auto wrapper = call(collect, 3);
    const auto native = call(wrapper, 9);
    check(table.method(helper).parameters == std::vector<TypeId>{table.byref(node)} &&
          table.method(collect).owner == table.core_type("GC") &&
          table.method(native).definition.image == core &&
          table.method(wrapper).parameters == std::vector<TypeId>{integer, integer, table.primitive(2)} &&
          table.method(native).parameters == std::vector<TypeId>{integer, integer, table.primitive(5)} &&
          (table.method(native).flags & 0x2000), "GC wrapper identities or signatures differ");

    const auto fill = entry("Fill");
    const auto array = table.szarray(cell);
    check(table.locals(fill) == std::vector<TypeId>{node, array, cell} &&
          table.base_type(array) == table.core_type("Array"), "Array or local type identity mismatch");
    const auto fill_array = call(fill, 0x28);
    const auto& target = table.method(fill_array);
    check(target.owner == table.core_type("Array") && target.arguments == std::vector<TypeId>{cell} &&
          target.parameters == std::vector<TypeId>{array, cell, integer, integer},
          "Incorrect framework MethodSpec binding");
    check(table.bind_type(fill_array, operand(table, fill_array, 0x21, 0xd0)) == cell &&
          table.bind_type(fill_array, operand(table, fill_array, 0x38, 0xd0)) == array,
          "Generic ldtoken binding mismatch");
    const auto fill_span = call(fill_array, 0x77);
    const auto span = table.method(fill_span).owner;
    const auto reference = table.byref(cell);
    check(table.locals(fill_array) == std::vector<TypeId>{integer, span} &&
          table.method(call(fill_array, 0x61)).result == reference &&
          table.method(call(fill_array, 0x68)).result == reference &&
          table.method(call(fill_array, 0x6e, 0x73)).owner == span &&
          table.type(span).arguments == std::vector<TypeId>{cell},
          "Array.Fill generic storage or constructor signature mismatch");
    const auto slot = table.bind_field(fill_span, operand(table, fill_span, 1, 0x7b));
    const auto& helper_fill = table.method(call(fill_span, 0x0e));
    check(table.field(slot).owner == span && table.field(slot).value == reference &&
          helper_fill.owner == table.core_type("SpanHelpers") &&
          helper_fill.parameters == std::vector<TypeId>{reference, table.primitive(0x19), cell},
          "Span.Fill field or helper signature mismatch");

    const auto dispatch = entry("Dispatch");
    const auto locals = table.locals(dispatch);
    const auto list = table.method(call(dispatch, 0, 0x73)).owner;
    const auto& add = table.method(call(dispatch, 0x17, 0x6f));
    const auto& enumerate = table.method(call(dispatch, 0x23, 0x6f));
    check(locals.size() == 4 && locals[1] != cell && locals[1] == locals[3] &&
          table.type(list).arguments == std::vector<TypeId>{locals[1]} &&
          add.parameters == table.type(list).arguments && enumerate.result == locals[2] &&
          table.type(list).definition.image == core, "Closed interface signature mismatch");
    bool saw_collection = false;
    const auto row = table.type(list).definition.token & 0xffffff;
    const auto& tables = table.scope().image(core).tables();
    table.relations(core).interfaces.visit(row, [&](Id token) {
        const auto coded = tables.column(token, 1);
        if ((coded & 3) == 2) {
            const auto implemented = table.bind_type_in(list, 0x1b000000 | (coded >> 2));
            saw_collection |= implemented == add.owner;
        }
    });
    check(saw_collection, "Missing closed collection interface");

    // Verify modreq(IsExternalInit) on VOID returns (C# init setters) and
    // modreq(IsVolatile) on fields while preserving raw signature identity.
    const auto& scope = table.scope();
    const auto core_method = [&](std::string_view ns, std::string_view type_name,
                                 std::string_view method_name) -> Definition {
        const auto owner = scope.find_type(core, ns, type_name);
        const auto& img = scope.image(core);
        const auto& rows = img.tables();
        const auto end = (owner.token & 0xffffffu) == rows.rows(2)
            ? rows.rows(6) + 1 : rows.column(owner.token + 1, 5);
        for (auto r = rows.column(owner.token, 5); r < end; ++r) {
            const auto tok = 0x06000000u | r;
            if (img.method(tok).name == method_name) {
                return {core, tok};
            }
        }
        throw std::runtime_error("Missing CoreLib test method");
    };
    const auto init_setter = core_method("System.Runtime.CompilerServices",
                                         "CompilerFeatureRequiredAttribute", "set_IsOptional");
    const auto init_owner = table.bind_type_in(table.module_type(core),
        scope.image(core).method(init_setter.token).owner);
    const auto closed_init = table.declared_method(init_owner, init_setter.token);
    check(table.method(closed_init).result == table.primitive(1) &&
          !table.method(closed_init).read_only_index &&
          table.method(closed_init).parameters == std::vector<TypeId>{table.primitive(2)},
          "modreq(IsExternalInit) setter did not bind to void(bool)");
    check(has_modifiers(scope, init_setter), "IsExternalInit modifier erased from raw signature");
    const auto init_tree = metadata::parse_signature(scope.image(core).method(init_setter.token).signature,
                                                     metadata::SignatureKind::MethodDef);
    check(required_external_init(scope, core, init_tree.return_type),
          "required_external_init missed CoreLib init setter");
    const auto plain_bool_void = core_method("System.Diagnostics.Tracing", "EventSource", "Dispose");
    check(!same_modifiers(scope, init_setter, plain_bool_void),
          "modreq(IsExternalInit) matched unmodified void(bool)");

    // Check executable modifier policy across positions (modreq vs modopt).
    const auto ext_tok = scope.find_type(core, "System.Runtime.CompilerServices", "IsExternalInit").token;
    const auto vol_tok = scope.find_type(core, "System.Runtime.CompilerServices", "IsVolatile").token;
    const auto const_tok = scope.find_type(core, "System.Runtime.CompilerServices", "IsConst").token;
    const auto in_tok = scope.find_type(core, "System.Runtime.InteropServices", "InAttribute").token;
    const auto obj_tok = scope.find_type(core, "System", "Object").token;
    const auto cc_tok = scope.find_type(core, "System.Runtime.CompilerServices", "CallConvMemberFunction").token;

    metadata::TypeSignature void_sig{};
    void_sig.element = 1;
    void_sig.modifiers = {{true, ext_tok}};
    check(check_executable_modifiers(scope, core, void_sig, ModifierContext::Return),
          "modreq(IsExternalInit) rejected on void return");
    check(!check_executable_modifiers(scope, core, void_sig, ModifierContext::Parameter),
          "modreq(IsExternalInit) accepted on parameter");
    void_sig.modifiers = {{false, ext_tok}};
    check(!check_executable_modifiers(scope, core, void_sig, ModifierContext::Return) &&
          !required_external_init(scope, core, void_sig),
          "modopt(IsExternalInit) must be rejected on void return");
    void_sig.modifiers = {{true, ext_tok}, {true, ext_tok}};
    check(!check_executable_modifiers(scope, core, void_sig, ModifierContext::Return),
          "duplicate modreq(IsExternalInit) accepted");

    metadata::TypeSignature int_sig{};
    int_sig.element = 8;
    int_sig.modifiers = {{true, vol_tok}};
    check(required_volatile_field(scope, core, int_sig) &&
          check_executable_modifiers(scope, core, int_sig, ModifierContext::Field) &&
          !check_executable_modifiers(scope, core, int_sig, ModifierContext::Parameter),
          "modreq(IsVolatile) field scope mismatch");
    int_sig.modifiers = {{false, vol_tok}};
    check(!required_volatile_field(scope, core, int_sig) &&
          !check_executable_modifiers(scope, core, int_sig, ModifierContext::Field) &&
          !check_executable_modifiers(scope, core, int_sig, ModifierContext::Return),
          "modopt(IsVolatile) must be rejected on fields");
    int_sig.modifiers = {{true, vol_tok}, {false, const_tok}};
    check(check_executable_modifiers(scope, core, int_sig, ModifierContext::Field),
          "modreq(IsVolatile) + modopt(IsConst) rejected on field");
    int_sig.modifiers = {{false, const_tok}};
    check(check_executable_modifiers(scope, core, int_sig, ModifierContext::Parameter) &&
          check_executable_modifiers(scope, core, int_sig, ModifierContext::Nested),
          "modopt(IsConst) rejected on int");
    int_sig.modifiers = {{false, cc_tok}};
    check(!check_executable_modifiers(scope, core, int_sig, ModifierContext::Return) &&
          !check_executable_modifiers(scope, core, int_sig, ModifierContext::Field),
          "CallConv modopt erroneously ignored");
    int_sig.modifiers = {{false, obj_tok}};
    check(!check_executable_modifiers(scope, core, int_sig, ModifierContext::Parameter),
          "unknown modopt erroneously ignored");
    int_sig.modifiers = {{true, obj_tok}};
    check(!check_executable_modifiers(scope, core, int_sig, ModifierContext::Parameter),
          "unknown modreq erroneously accepted");
    int_sig.modifiers = {{true, 0x1b000001u}};
    check(!required_volatile_field(scope, core, int_sig) &&
          !check_executable_modifiers(scope, core, int_sig, ModifierContext::Field),
          "TypeSpec modifier accepted in executable projection");

    metadata::TypeSignature byref_sig{};
    byref_sig.element = 0x10;
    byref_sig.children.push_back(metadata::TypeSignature{});
    byref_sig.children[0].element = 8;
    byref_sig.modifiers = {{true, in_tok}, {false, const_tok}};
    bool ro = false;
    check(check_executable_modifiers(scope, core, byref_sig, ModifierContext::Return, &ro) && ro,
          "modreq(InAttribute) + modopt(IsConst) lost read_only_return");
    byref_sig.modifiers = {{false, in_tok}};
    ro = false;
    check(!check_executable_modifiers(scope, core, byref_sig, ModifierContext::Return, &ro) && !ro &&
          !check_executable_modifiers(scope, core, byref_sig, ModifierContext::Parameter),
          "modopt(InAttribute) must be rejected on byref");
    byref_sig.modifiers = {{true, vol_tok}};
    check(!required_volatile_field(scope, core, byref_sig) &&
          !check_executable_modifiers(scope, core, byref_sig, ModifierContext::Field),
          "volatile accepted on byref field");

    // TypeSpec custom modifiers in same_modifiers / modifier_detail::same must
    // compare structurally without throwing on TypeSpec tokens.
    const auto spec_count = scope.image(core).tables().rows(27);
    check(spec_count >= 2, "expected TypeSpec rows in CoreLib");
    metadata::TypeSignature ts_a{}, ts_b{}, ts_c{};
    ts_a.element = 8;
    ts_a.modifiers = {{false, 0x1b000001u}};
    ts_b.element = 8;
    ts_b.modifiers = {{false, 0x1b000001u}};
    ts_c.element = 8;
    ts_c.modifiers = {{false, 0x1b000002u}};
    check(modifier_detail::same(scope, core, ts_a, core, ts_b),
          "identical TypeSpec custom modifiers failed to match");
    check(!modifier_detail::same(scope, core, ts_a, core, ts_c),
          "distinct TypeSpec custom modifiers matched");
    ts_b.modifiers[0].required = true;
    check(!modifier_detail::same(scope, core, ts_a, core, ts_b),
          "modopt and modreq TypeSpec modifiers matched");

    // Verify types::is_byref_like(const InstantiationTable&, TypeId) works on a
    // const table both before (table-12 fallback) and after relations() caching.
    {
        InstantiationTable fresh(scope);
        const auto core_mod = fresh.module_type(core);
        const auto dec_id = fresh.bind_type_in(core_mod, scope.find_type(core, "System", "Decimal").token);
        const auto typed_ref = fresh.primitive(0x16);
        const auto int_id = fresh.primitive(8);
        const auto arg_iter = fresh.core_type("ArgIterator");
        const InstantiationTable& const_ref = fresh;
        check(const_ref.relations_if_present(core) == nullptr, "expected uncached relations");
        check(!is_byref_like(const_ref, dec_id) && !is_byref_like(const_ref, int_id),
              "const is_byref_like falsely flagged non-byref-like type");
        check(is_byref_like(const_ref, typed_ref) && is_byref_like(const_ref, arg_iter),
              "const is_byref_like missed byref-like type before relations cache");
        (void)fresh.relations(core);
        check(const_ref.relations_if_present(core) != nullptr, "expected cached relations");
        check(!is_byref_like(const_ref, dec_id) && is_byref_like(const_ref, arg_iter),
              "const is_byref_like mismatch after relations cache");

        // Pure-const enum_underlying_element, has_finalizer_override,
        // is_finalizer_method, is_szarray_generic_interface (pre- and post-cache),
        // plus InstantiationTable::instantiate_method.
        InstantiationTable pure(scope);
        const auto p_mod = pure.module_type(core);
        const auto p_int = pure.primitive(8);
        const auto p_obj = pure.primitive(0x1c);
        const auto p_str = pure.primitive(0x0e);
        const auto p_void = pure.primitive(1);
        const auto p_tref = pure.primitive(0x16);
        const auto p_byref = pure.byref(p_int);
        const auto p_arr = pure.szarray(p_int);
        const auto p_enum_base = pure.core_type("Enum");
        const auto p_val_base = pure.core_type("ValueType");
        const auto p_dec = pure.core_type("Decimal");
        const auto bind_core = [&](std::string_view ns, std::string_view name) {
            return pure.bind_type_in(p_mod, scope.find_type(core, ns, name).token);
        };
        const auto find_method_tok = [&](std::string_view ns, std::string_view type_name,
                                         std::string_view method_name) -> Id {
            const auto owner = scope.find_type(core, ns, type_name);
            const auto& img = scope.image(core);
            const auto& rows = img.tables();
            const auto end = (owner.token & 0xffffffu) == rows.rows(2)
                ? rows.rows(6) + 1 : rows.column(owner.token + 1, 5);
            for (auto r = rows.column(owner.token, 5); r < end; ++r) {
                const auto tok = 0x06000000u | r;
                if (img.method(tok).name == method_name) {
                    return tok;
                }
            }
            throw std::runtime_error("Missing CoreLib test method");
        };

        const auto e_i1 = bind_core("System.Reflection.Emit", "ScopeAction");
        const auto e_u1 = bind_core("System.Security", "SecurityRuleSet");
        const auto e_i2 = bind_core("System.Runtime.InteropServices", "InvokeFlags");
        const auto e_u2 = bind_core("System.Globalization", "CalendarId");
        const auto e_i4 = bind_core("System", "DayOfWeek");
        const auto e_u4 = bind_core("System.Reflection", "InvocationFlags");
        const auto e_i8 = bind_core("System.Diagnostics.Tracing", "EventKeywords");

        const auto obj_fin = pure.declared_method(p_obj, find_method_tok("System", "Object", "Finalize"));
        const auto obj_str = pure.declared_method(p_obj, find_method_tok("System", "Object", "ToString"));
        const auto idisp = bind_core("System", "IDisposable");
        const auto idisp_dispose = pure.declared_method(idisp, find_method_tok("System", "IDisposable", "Dispose"));
        const auto weak_ref = bind_core("System", "WeakReference");
        const auto weak_ref_fin = pure.declared_method(weak_ref, find_method_tok("System", "WeakReference", "Finalize"));
        const auto weak_ref_get = pure.declared_method(weak_ref, find_method_tok("System", "WeakReference", "get_Target"));
        const auto weak_ref_open = pure.bind_type_token(obj_str, scope.find_type(core, "System", "WeakReference`1").token);
        const auto weak_ref_obj = pure.construct_unary(weak_ref_open, p_obj);
        const auto weak_ref_obj_fin = pure.declared_method(weak_ref_obj,
            find_method_tok("System", "WeakReference`1", "Finalize"));
        const auto crit_fin = bind_core("System.Runtime.ConstrainedExecution", "CriticalFinalizerObject");
        const auto crit_fin_m = pure.declared_method(crit_fin,
            find_method_tok("System.Runtime.ConstrainedExecution", "CriticalFinalizerObject", "Finalize"));
        const auto safe_handle = bind_core("System.Runtime.InteropServices", "SafeHandle");
        const auto safe_handle_fin = pure.declared_method(safe_handle,
            find_method_tok("System.Runtime.InteropServices", "SafeHandle", "Finalize"));
        const auto safe_zero = bind_core("Microsoft.Win32.SafeHandles", "SafeHandleZeroOrMinusOneIsInvalid");
        const auto pool_es = bind_core("System.Buffers", "ArrayPoolEventSource");
        const auto thread_ty = bind_core("System.Threading", "Thread");
        const auto list_open = pure.bind_type_token(obj_str, scope.find_type(core, "System.Collections.Generic", "List`1").token);
        const auto list_int = pure.construct_unary(list_open, p_int);
        const auto ilist_open = pure.bind_type_token(obj_str, scope.find_type(core, "System.Collections.Generic", "IList`1").token);
        const auto ilist_int = pure.construct_unary(ilist_open, p_int);
        const auto icol_int = pure.construct_unary(
            pure.bind_type_token(obj_str, scope.find_type(core, "System.Collections.Generic", "ICollection`1").token), p_int);
        const auto ienum_int = pure.construct_unary(
            pure.bind_type_token(obj_str, scope.find_type(core, "System.Collections.Generic", "IEnumerable`1").token), p_int);
        const auto iro_list_int = pure.construct_unary(
            pure.bind_type_token(obj_str, scope.find_type(core, "System.Collections.Generic", "IReadOnlyList`1").token), p_int);
        const auto iro_col_int = pure.construct_unary(
            pure.bind_type_token(obj_str, scope.find_type(core, "System.Collections.Generic", "IReadOnlyCollection`1").token), p_int);
        const auto icomp_int = pure.construct_unary(
            pure.bind_type_token(obj_str, scope.find_type(core, "System", "IComparable`1").token), p_int);
        const auto ilist_nongeneric = bind_core("System.Collections", "IList");

        const auto check_const_queries = [&](const InstantiationTable& ct) {
            check(enum_underlying_element(ct, e_i1) == 0x04u &&
                  enum_underlying_element(ct, e_u1) == 0x05u &&
                  enum_underlying_element(ct, e_i2) == 0x06u &&
                  enum_underlying_element(ct, e_u2) == 0x07u &&
                  enum_underlying_element(ct, e_i4) == 0x08u &&
                  enum_underlying_element(ct, e_u4) == 0x09u &&
                  enum_underlying_element(ct, e_i8) == 0x0au,
                  "enum_underlying_element mismatch across CoreLib backing types");
            check(enum_underlying_element(ct, 0) == 0 &&
                  enum_underlying_element(ct, p_enum_base) == 0 &&
                  enum_underlying_element(ct, p_val_base) == 0 &&
                  enum_underlying_element(ct, p_obj) == 0 &&
                  enum_underlying_element(ct, p_str) == 0 &&
                  enum_underlying_element(ct, p_int) == 0 &&
                  enum_underlying_element(ct, p_dec) == 0 &&
                  enum_underlying_element(ct, p_arr) == 0 &&
                  enum_underlying_element(ct, p_byref) == 0 &&
                  enum_underlying_element(ct, p_void) == 0 &&
                  enum_underlying_element(ct, p_tref) == 0 &&
                  enum_underlying_element(ct, idisp) == 0 &&
                  enum_underlying_element(ct, ilist_int) == 0 &&
                  enum_underlying_element(ct, p_mod) == 0,
                  "enum_underlying_element falsely classified non-enum");

            check(!has_finalizer_override(ct, 0) &&
                  !has_finalizer_override(ct, p_obj) &&
                  !has_finalizer_override(ct, p_str) &&
                  !has_finalizer_override(ct, p_int) &&
                  !has_finalizer_override(ct, p_dec) &&
                  !has_finalizer_override(ct, e_i4) &&
                  !has_finalizer_override(ct, p_val_base) &&
                  !has_finalizer_override(ct, p_enum_base) &&
                  !has_finalizer_override(ct, p_arr) &&
                  !has_finalizer_override(ct, p_byref) &&
                  !has_finalizer_override(ct, p_void) &&
                  !has_finalizer_override(ct, p_tref) &&
                  !has_finalizer_override(ct, idisp) &&
                  !has_finalizer_override(ct, ilist_int) &&
                  !has_finalizer_override(ct, list_int) &&
                  !has_finalizer_override(ct, list_open) &&
                  !has_finalizer_override(ct, p_mod),
                  "has_finalizer_override falsely flagged non-finalizable type");
            check(has_finalizer_override(ct, weak_ref) &&
                  has_finalizer_override(ct, weak_ref_obj) &&
                  has_finalizer_override(ct, weak_ref_open) &&
                  has_finalizer_override(ct, crit_fin) &&
                  has_finalizer_override(ct, safe_handle) &&
                  has_finalizer_override(ct, safe_zero) &&
                  has_finalizer_override(ct, pool_es) &&
                  has_finalizer_override(ct, thread_ty),
                  "has_finalizer_override missed finalizable CoreLib class");

            check(is_finalizer_method(ct, obj_fin) &&
                  is_finalizer_method(ct, weak_ref_fin) &&
                  is_finalizer_method(ct, weak_ref_obj_fin) &&
                  is_finalizer_method(ct, crit_fin_m) &&
                  is_finalizer_method(ct, safe_handle_fin),
                  "is_finalizer_method missed finalizer declaration");
            check(!is_finalizer_method(ct, 0) &&
                  !is_finalizer_method(ct, obj_str) &&
                  !is_finalizer_method(ct, weak_ref_get) &&
                  !is_finalizer_method(ct, idisp_dispose),
                  "is_finalizer_method falsely flagged non-finalizer method");

            check(is_szarray_generic_interface(ct, ilist_int) &&
                  is_szarray_generic_interface(ct, icol_int) &&
                  is_szarray_generic_interface(ct, ienum_int) &&
                  is_szarray_generic_interface(ct, iro_list_int) &&
                  is_szarray_generic_interface(ct, iro_col_int),
                  "is_szarray_generic_interface missed SZArray generic interface");
            check(!is_szarray_generic_interface(ct, 0) &&
                  !is_szarray_generic_interface(ct, ilist_open) &&
                  !is_szarray_generic_interface(ct, ilist_nongeneric) &&
                  !is_szarray_generic_interface(ct, icomp_int) &&
                  !is_szarray_generic_interface(ct, idisp) &&
                  !is_szarray_generic_interface(ct, list_int) &&
                  !is_szarray_generic_interface(ct, p_arr) &&
                  !is_szarray_generic_interface(ct, p_obj),
                  "is_szarray_generic_interface falsely matched non-SZArray interface");
        };

        const InstantiationTable& const_pure = pure;
        check(const_pure.relations_if_present(core) == nullptr, "expected uncached pure table");
        check_const_queries(const_pure);
        (void)pure.relations(core);
        check(const_pure.relations_if_present(core) != nullptr, "expected cached pure table");
        check_const_queries(const_pure);

        // InstantiationTable::instantiate_method positive & negative controls.
        const auto sz_helper = pure.core_type("SZArrayHelper");
        const auto get_item_tok = find_method_tok("System", "SZArrayHelper", "get_Item");
        const auto get_count_tok = find_method_tok("System", "SZArrayHelper", "get_Count");
        const auto sz_item_int = pure.instantiate_method(sz_helper, get_item_tok, {p_int});
        const auto sz_item_obj = pure.instantiate_method(sz_helper, get_item_tok, {p_obj});
        const auto sz_item_arr = pure.instantiate_method(sz_helper, get_item_tok, {p_arr});
        const auto sz_count_int = pure.instantiate_method(sz_helper, get_count_tok, {p_int});
        check(sz_item_int == pure.instantiate_method(sz_helper, get_item_tok, {p_int}) &&
              sz_item_int != sz_item_obj && sz_item_int != sz_item_arr &&
              pure.method(sz_item_int).owner == sz_helper &&
              pure.method(sz_item_int).arguments == std::vector<TypeId>{p_int} &&
              pure.method(sz_item_int).result == p_int &&
              pure.method(sz_item_int).parameters == std::vector<TypeId>{p_int} &&
              pure.method(sz_item_arr).result == p_arr &&
              pure.method(sz_count_int).result == p_int &&
              pure.method(sz_count_int).parameters.empty(),
              "instantiate_method produced incorrect SZArrayHelper signature");
        check(pure.instantiate_method(p_obj, find_method_tok("System", "Object", "ToString"), {}) == obj_str,
              "instantiate_method with empty arguments diverged from declared_method");
        reject(Error::BadImage, [&] { pure.instantiate_method(sz_helper, get_item_tok, {}); });
        reject(Error::BadImage, [&] { pure.instantiate_method(sz_helper, get_item_tok, {p_int, p_int}); });
        reject(Error::BadImage, [&] { pure.instantiate_method(p_obj, find_method_tok("System", "Object", "ToString"), {p_int}); });
        reject(Error::ResolutionFailed, [&] { pure.instantiate_method(sz_helper, find_method_tok("System", "Object", "ToString"), {}); });
        reject(Error::BadImage, [&] { pure.instantiate_method(sz_helper, 0x04000001u, {p_int}); });
        reject(Error::BadImage, [&] { pure.instantiate_method(sz_helper, 0x06000000u, {p_int}); });
        reject(Error::Unsupported, [&] { pure.instantiate_method(list_open, find_method_tok("System.Collections.Generic", "List`1", "Add"), {}); });
        reject(Error::Unsupported, [&] { pure.instantiate_method(p_arr, get_item_tok, {p_int}); });
        reject(Error::Unsupported, [&] { pure.instantiate_method(sz_helper, get_item_tok, {list_open}); });
        reject(Error::BadImage, [&] { pure.instantiate_method(sz_helper, get_item_tok, {p_void}); });
        reject(Error::BadImage, [&] { pure.instantiate_method(sz_helper, get_item_tok, {p_byref}); });
        reject(Error::BadImage, [&] { pure.instantiate_method(sz_helper, get_item_tok, {p_tref}); });
        reject(Error::BadArgument, [&] { pure.instantiate_method(sz_helper, get_item_tok, {0}); });
        check(pure.instantiate_method(sz_helper, get_item_tok, {p_int}) == sz_item_int,
              "Failed instantiate_method corrupted existing identity");
    }
}

void run(const std::filesystem::path& input, const std::filesystem::path& framework) {
    const CliImage cases(bytes(read(input)));
    const FrameworkInput runtime(bytes(read(framework / "System.Runtime.dll")),
                                 "win-x64", FrameworkRole::Runtime);
    const FrameworkInput collections(bytes(read(framework / "System.Collections.dll")),
                                     "win-x64", FrameworkRole::Collections);
    const FrameworkInput core(bytes(read(framework / "System.Private.CoreLib.dll")),
                              "win-x64", FrameworkRole::CoreLib);
    const BindingScope directory({&cases, &runtime.image(), &collections.image(), &core.image()},
                                 {&runtime, &collections, &core});
    InstantiationTable table(directory);
    verify(table, 0, 3);
    const BindingScope reversed({&core.image(), &collections.image(), &runtime.image(), &cases},
                                {&core, &collections, &runtime});
    InstantiationTable reordered(reversed);
    verify(reordered, 3, 0);

    // Change the TypeSpec's nominal kind without changing its declaration,
    // generic arguments or signature length. Field layout cannot repair it.
    const auto root = cases.resolve_i32("Nova.Tests.KernelCases", "Interior", "i32(i32)");
    const auto spec = operand(table, table.entry({0, root}), 1, 0x8d);
    const auto blob = cases.tables().blob(cases.tables().column(spec, 0));
    check(blob.size >= 2 && blob.data[0] == 0x15 && blob.data[1] == 0x11, "Expected generic value type");
    const auto file = cases.file();
    std::vector<std::uint8_t> bad(file.data, file.data + file.size);
    bad[static_cast<std::size_t>(blob.data - file.data) + 1] = 0x12;
    const CliImage wrong(bytes(bad));
    const BindingScope conflicting({&wrong, &runtime.image(), &collections.image(), &core.image()},
                                   {&runtime, &collections, &core});
    InstantiationTable invalid(conflicting);
    const auto id = invalid.entry({0, root});
    reject(Error::BadImage, [&] { invalid.bind_type(id, spec); });
    check(invalid.entry({0, root}) == id, "Failed signature binding damaged existing identity");

    const BindingScope plain({&cases});
    InstantiationTable unbound(plain);
    reject(Error::ResolutionFailed, [&] { unbound.core_type("Object"); });
    check(!unbound.type(unbound.primitive(8)).definition.token, "Untrusted primitive mapping");
    const auto unbound_entry = unbound.entry({0, root});
    const auto unbound_owner = unbound.method(unbound_entry).owner;
    check(enum_underlying_element(unbound, unbound_owner) == 0 &&
          !has_finalizer_override(unbound, unbound_owner) &&
          !is_finalizer_method(unbound, unbound_entry) &&
          !is_szarray_generic_interface(unbound, unbound_owner),
          "CoreLib-free const assignability queries must return false/0 cleanly");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "Expected KernelCases.dll and framework directory");
        run(argv[1], argv[2]);
        std::puts("Framework instance binding OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Binding failure %d at token %08X: %s\n",
                     static_cast<int>(failure.code), failure.token, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
