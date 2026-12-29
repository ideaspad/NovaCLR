#ifndef NOVACLR_VM_TYPED_DYNAMIC_BIND_H
#define NOVACLR_VM_TYPED_DYNAMIC_BIND_H

#include "metadata/assembly_refs.h"
#include "vm/typed/bind_extension.h"

#include <deque>
#include <tuple>

namespace novaclr::vm::typed {

namespace dynamic_detail {
inline bool csharp(const Module& module, uint32_t token, std::string_view name) {
    const auto row = token & 0xffffffu;
    if ((token >> 24) != 1 || !row || row > module.tables.count(1) ||
        module.tables.string(module.tables.get(1, row, 1)) != name ||
        module.tables.string(module.tables.get(1, row, 2)) != "Microsoft.CSharp.RuntimeBinder") return false;
    const auto scope = module.tables.get(1, row, 0);
    return (scope & 3) == 2 && (scope >> 2) && (scope >> 2) <= module.tables.count(35) &&
        metadata::read_assembly_ref(module.pe, module.tables, scope >> 2) ==
        "Microsoft.CSharp, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
}

inline bool named(const Module& module, uint32_t token, std::string_view name,
                  std::string_view ns = "System.Dynamic") {
    const auto row = token & 0xffffffu;
    if ((token >> 24) != 1 || !row || row > module.tables.count(1) ||
        module.tables.string(module.tables.get(1, row, 1)) != name ||
        module.tables.string(module.tables.get(1, row, 2)) != ns) return false;
    const auto scope = module.tables.get(1, row, 0);
    return (scope & 3) == 2 && (scope >> 2) && (scope >> 2) <= module.tables.count(35) &&
        metadata::read_assembly_ref(module.pe, module.tables, scope >> 2) ==
        "System.Linq.Expressions, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
}

inline constexpr Type expression{Kind::DynamicHandle, 1};
inline constexpr Type restriction{Kind::DynamicHandle, 2};
inline constexpr Type meta{Kind::DynamicHandle, 3};
inline constexpr Type call_info{Kind::DynamicHandle, 4};
inline constexpr Type names{Kind::DynamicHandle, 5};
inline constexpr Type argument{Kind::DynamicHandle, 6};
inline constexpr Type arguments{Kind::DynamicHandle, 7};
inline constexpr Type metas{Kind::DynamicHandle, 8};
inline constexpr Type site_binder{Kind::DynamicHandle, 9};
inline constexpr Type meta_binder{Kind::DynamicHandle, 10};
inline constexpr Type binary_binder{Kind::DynamicHandle, 11};
inline constexpr Type unary_binder{Kind::DynamicHandle, 12};
inline constexpr Type convert_binder{Kind::DynamicHandle, 13};
inline constexpr Type get_member{Kind::DynamicHandle, 14};
inline constexpr Type set_member{Kind::DynamicHandle, 15};
inline constexpr Type get_index{Kind::DynamicHandle, 16};
inline constexpr Type set_index{Kind::DynamicHandle, 17};
inline constexpr Type invoke_binder{Kind::DynamicHandle, 18};
inline constexpr Type invoke_member{Kind::DynamicHandle, 19};
inline constexpr Type constructor{Kind::DynamicHandle, 20};
inline constexpr Type is_event{Kind::DynamicHandle, 21};
inline constexpr Type invoke_on_get{Kind::DynamicHandle, 22};
inline constexpr Type member_names{Kind::DynamicHandle, 23};
inline constexpr Type expando{Kind::DynamicHandle, 24};
inline constexpr Type provider{Kind::DynamicHandle, 25};
inline constexpr Type unary_expression{Kind::DynamicHandle, 26};
inline constexpr Type binary_expression{Kind::DynamicHandle, 27};
inline constexpr Type member_expression{Kind::DynamicHandle, 28};
inline constexpr Type index_expression{Kind::DynamicHandle, 29};
inline constexpr Type call_expression{Kind::DynamicHandle, 30};
inline constexpr Type constant_expression{Kind::DynamicHandle, 31};
inline constexpr Type create_instance{Kind::DynamicHandle, 32};
inline constexpr Type delete_member{Kind::DynamicHandle, 33};
inline constexpr Type delete_index{Kind::DynamicHandle, 34};
inline constexpr Type goto_expression{Kind::DynamicHandle, 35};
inline constexpr Type dynamic_expression{Kind::DynamicHandle, 36};
inline constexpr Type parameter_expr{Kind::DynamicHandle, 37};
inline constexpr Type parameters{Kind::DynamicHandle, 38};
inline constexpr Type parameter_view{Kind::DynamicHandle, 39};
inline constexpr Type label_target{Kind::DynamicHandle, 40};
inline constexpr Type conditional_expr{Kind::DynamicHandle, 41};
inline constexpr Type type_binary_expr{Kind::DynamicHandle, 42};
inline constexpr Type call_site{Kind::DynamicHandle, 43};
inline constexpr Type int_site{Kind::DynamicHandle, 44};         // object -> int
inline constexpr Type object_site{Kind::DynamicHandle, 45};      // object -> object
inline constexpr Type pair_site{Kind::DynamicHandle, 46};        // object, object -> object
inline constexpr Type indexed_site{Kind::DynamicHandle, 47};     // object, int -> object
inline constexpr Type bool_site{Kind::DynamicHandle, 48};        // object -> bool
inline constexpr Type comparison_site{Kind::DynamicHandle, 49};  // object, object -> bool
inline constexpr Type char_site{Kind::DynamicHandle, 56};        // object -> char
inline constexpr Type lambda_expr{Kind::DynamicHandle, 57};
inline constexpr Type default_expr{Kind::DynamicHandle, 58};
inline constexpr Type block_expr{Kind::DynamicHandle, 59};
inline constexpr Type expression_array{Kind::DynamicHandle, 60};
inline constexpr Type expression_view{Kind::DynamicHandle, 61};
inline constexpr Type char_target{Kind::DynamicHandle, 62};
inline constexpr Type invocation_expr{Kind::DynamicHandle, 63};
inline constexpr Type label_expr{Kind::DynamicHandle, 64};
inline constexpr Type loop_expr{Kind::DynamicHandle, 65};
inline constexpr Type runtime_variables{Kind::DynamicHandle, 66};
inline constexpr Type expression_sequence{Kind::DynamicHandle, 67};
inline constexpr Type parameter_sequence{Kind::DynamicHandle, 68};
inline constexpr Type symbol_document{Kind::DynamicHandle, 69};
inline constexpr Type debug_expression{Kind::DynamicHandle, 70};
inline constexpr Type debug_generator{Kind::DynamicHandle, 71};
inline constexpr Type switch_expr{Kind::DynamicHandle, 72};
inline constexpr Type switch_case{Kind::DynamicHandle, 73};
inline constexpr Type case_array{Kind::DynamicHandle, 74};
inline constexpr Type case_view{Kind::DynamicHandle, 75};
inline constexpr Type case_sequence{Kind::DynamicHandle, 76};
inline constexpr Type try_expr{Kind::DynamicHandle, 77};
inline constexpr Type handler{Kind::DynamicHandle, 78};
inline constexpr Type handler_array{Kind::DynamicHandle, 79};
inline constexpr Type handler_view{Kind::DynamicHandle, 80};
inline constexpr Type handler_sequence{Kind::DynamicHandle, 81};
inline constexpr Type new_array_expr{Kind::DynamicHandle, 82};
inline constexpr std::string_view expressions = "System.Linq.Expressions";
}  // namespace dynamic_detail

inline bool dynamic_handle(Type type) {
    return type.kind == Kind::DynamicHandle && type.token >= 1 && type.token <= 82;
}

inline bool dynamic_site(Type type) {
    return type.kind == Kind::DynamicHandle && ((type.token >= 44 && type.token <= 49) ||
        type == dynamic_detail::char_site);
}

inline bool dynamic_target(Type type) {
    return type.kind == Kind::DynamicHandle && ((type.token >= 50 && type.token <= 55) ||
        type == dynamic_detail::char_target);
}

inline Type dynamic_site_shape(const Module& module, Shape& shape) {
    using namespace dynamic_detail;
    uint32_t token;
    constexpr std::string_view ns = "System.Runtime.CompilerServices";
    if (!shape.take({0x15, 0x12}) || !shape.type_ref(token)) return {};
    const bool site = named(module, token, "CallSite`1", ns);
    if (site && (!shape.take({1, 0x15, 0x12}) || !shape.type_ref(token))) return {};
    const bool single = runtime_type(module, token & 0xffffffu, "Func`3");
    if (!single && !runtime_type(module, token & 0xffffffu, "Func`4")) return {};
    if (!shape.take({static_cast<uint8_t>(single ? 3 : 4), 0x12}) ||
        !shape.type_ref(token) || !named(module, token, "CallSite", ns) || !shape.take({0x1c})) return {};
    Type result;
    if (single) {
        if (shape.take({8})) result = int_site;
        else if (shape.take({3})) result = char_site;
        else if (shape.take({0x1c})) result = object_site;
        else if (shape.take({2})) result = bool_site;
        else return {};
    } else if (shape.take({8})) {
        if (!shape.take({0x1c})) return {};
        result = indexed_site;
    } else {
        if (!shape.take({0x1c})) return {};
        if (shape.take({0x1c})) result = pair_site;
        else if (shape.take({2})) result = comparison_site;
        else return {};
    }
    if (!site) result.token += 6;
    return result;
}

inline Type dynamic_site_type(const Module& module, metadata::FileRange blob) {
    Shape shape(module, blob);
    const auto result = dynamic_site_shape(module, shape);
    return shape.end() ? result : Type{};
}

inline Type dynamic_site_spec(const Module& module, uint32_t token) {
    const auto row = token & 0xffffffu;
    if (token >> 24 != 27 || !row || row > module.tables.count(27)) return {};
    return dynamic_site_type(module, module.tables.blob(module.tables.get(27, row, 0)));
}

inline Type dynamic_array(Type element) {
    using namespace dynamic_detail;
    return element == meta ? metas : element == argument ? arguments : element == parameter_expr ? parameters :
           element == expression ? expression_array : element == switch_case ? case_array :
           element == handler ? handler_array : Type{};
}

inline Type dynamic_element(Type array) {
    using namespace dynamic_detail;
    return array == metas ? meta : array == arguments ? argument : array == parameters ? parameter_expr :
           array == expression_array ? expression : array == case_array ? switch_case :
           array == handler_array ? handler : Type{};
}

inline bool dynamic_assignable(Type expected, Type actual) {
    using namespace dynamic_detail;
    if (!dynamic_handle(expected)) return false;
    if (actual.kind == Kind::Null || actual == expected) return true;
    if (!dynamic_handle(actual)) return false;
    if (expected == expression) return (actual.token >= unary_expression.token &&
        actual.token <= constant_expression.token) || actual == goto_expression || actual == dynamic_expression ||
        actual == parameter_expr || actual == conditional_expr || actual == type_binary_expr ||
        actual == lambda_expr || actual == default_expr || actual == block_expr || actual == invocation_expr ||
        actual == label_expr || actual == loop_expr || actual == runtime_variables || actual == debug_expression ||
        actual == switch_expr || actual == try_expr || actual == new_array_expr;
    if (expected == provider) return actual == expando;
    if (expected == expression_sequence) return actual == expression_array || actual == expression_view;
    if (expected == parameter_sequence) return actual == parameters || actual == parameter_view;
    if (expected == case_sequence) return actual == case_array || actual == case_view;
    if (expected == handler_sequence) return actual == handler_array || actual == handler_view;
    if (expected == call_site) return dynamic_site(actual);
    if (expected == invoke_on_get) return actual == get_member;
    if (expected == site_binder || expected == meta_binder)
        return (actual.token >= meta_binder.token && actual.token <= is_event.token) ||
            actual == create_instance || actual == delete_member || actual == delete_index;
    return false;
}

inline Type dynamic_type(const Module& module, uint32_t token) {
    using namespace dynamic_detail;
    if (named(module, token, "DynamicMetaObject")) return meta;
    if (named(module, token, "BindingRestrictions")) return restriction;
    if (named(module, token, "CallInfo")) return call_info;
    if (csharp(module, token, "CSharpArgumentInfo")) return argument;
    if (named(module, token, "CallSiteBinder", "System.Runtime.CompilerServices")) return site_binder;
    if (named(module, token, "CallSite", "System.Runtime.CompilerServices")) return call_site;
    if (named(module, token, "DynamicMetaObjectBinder")) return meta_binder;
    if (named(module, token, "CreateInstanceBinder")) return create_instance;
    if (named(module, token, "DeleteMemberBinder")) return delete_member;
    if (named(module, token, "DeleteIndexBinder")) return delete_index;
    if (named(module, token, "BinaryOperationBinder")) return binary_binder;
    if (named(module, token, "UnaryOperationBinder")) return unary_binder;
    if (named(module, token, "ConvertBinder")) return convert_binder;
    if (named(module, token, "GetMemberBinder")) return get_member;
    if (named(module, token, "SetMemberBinder")) return set_member;
    if (named(module, token, "GetIndexBinder")) return get_index;
    if (named(module, token, "SetIndexBinder")) return set_index;
    if (named(module, token, "InvokeBinder")) return invoke_binder;
    if (named(module, token, "InvokeMemberBinder")) return invoke_member;
    if (named(module, token, "IInvokeOnGetBinder")) return invoke_on_get;
    if (named(module, token, "ExpandoObject")) return expando;
    if (named(module, token, "IDynamicMetaObjectProvider")) return provider;
    if (named(module, token, "UnaryExpression", expressions)) return unary_expression;
    if (named(module, token, "BinaryExpression", expressions)) return binary_expression;
    if (named(module, token, "MemberExpression", expressions)) return member_expression;
    if (named(module, token, "IndexExpression", expressions)) return index_expression;
    if (named(module, token, "MethodCallExpression", expressions)) return call_expression;
    if (named(module, token, "GotoExpression", expressions)) return goto_expression;
    if (named(module, token, "DynamicExpression", expressions)) return dynamic_expression;
    if (named(module, token, "ParameterExpression", expressions)) return parameter_expr;
    if (named(module, token, "LambdaExpression", expressions)) return lambda_expr;
    if (named(module, token, "SymbolDocumentInfo", expressions)) return symbol_document;
    if (named(module, token, "DebugInfoExpression", expressions)) return debug_expression;
    if (named(module, token, "SwitchExpression", expressions)) return switch_expr;
    if (named(module, token, "SwitchCase", expressions)) return switch_case;
    if (named(module, token, "TryExpression", expressions)) return try_expr;
    if (named(module, token, "CatchBlock", expressions)) return handler;
    if (named(module, token, "NewArrayExpression", expressions)) return new_array_expr;
    if (named(module, token, "DebugInfoGenerator", "System.Runtime.CompilerServices")) return debug_generator;
    if (named(module, token, "DefaultExpression", expressions)) return default_expr;
    if (named(module, token, "BlockExpression", expressions)) return block_expr;
    if (named(module, token, "InvocationExpression", expressions)) return invocation_expr;
    if (named(module, token, "LabelExpression", expressions)) return label_expr;
    if (named(module, token, "LoopExpression", expressions)) return loop_expr;
    if (named(module, token, "RuntimeVariablesExpression", expressions)) return runtime_variables;
    if (named(module, token, "LabelTarget", expressions)) return label_target;
    if (named(module, token, "ConditionalExpression", expressions)) return conditional_expr;
    if (named(module, token, "TypeBinaryExpression", expressions)) return type_binary_expr;
    if (named(module, token, "ConstantExpression", expressions)) return constant_expression;
    if (named(module, token, "Expression", expressions)) return expression;
    return {};
}

inline bool dynamic_binder_base(const Module& module, uint32_t token) {
    const auto base = dynamic_type(module, token);
    return base == dynamic_detail::site_binder || dynamic_assignable(dynamic_detail::meta_binder, base);
}

inline bool dynamic_parameter_view(const Module& module, Shape& shape) {
    uint32_t token;
    return shape.take({0x15, 0x12}) && shape.runtime("ReadOnlyCollection`1", "System.Collections.ObjectModel") &&
           shape.take({1, 0x12}) && shape.type_ref(token) && dynamic_type(module, token) == dynamic_detail::parameter_expr;
}

inline bool dynamic_expression_view(const Module& module, Shape& shape) {
    uint32_t token;
    return shape.take({0x15, 0x12}) && shape.runtime("ReadOnlyCollection`1", "System.Collections.ObjectModel") &&
           shape.take({1, 0x12}) && shape.type_ref(token) && dynamic_type(module, token) == dynamic_detail::expression;
}

inline bool dynamic_handler_view(const Module& module, Shape& shape) {
    uint32_t token;
    return shape.take({0x15, 0x12}) && shape.runtime("ReadOnlyCollection`1", "System.Collections.ObjectModel") &&
           shape.take({1, 0x12}) && shape.type_ref(token) && dynamic_type(module, token) == dynamic_detail::handler;
}

inline bool dynamic_case_view(const Module& module, Shape& shape) {
    uint32_t token;
    return shape.take({0x15, 0x12}) && shape.runtime("ReadOnlyCollection`1", "System.Collections.ObjectModel") &&
           shape.take({1, 0x12}) && shape.type_ref(token) && dynamic_type(module, token) == dynamic_detail::switch_case;
}

inline uint32_t dynamic_lambda_func(const Module& module, Shape& shape) {
    uint32_t token;
    if (!shape.take({0x15, 0x12}) || !shape.type_ref(token)) return 0;
    // Map exact Func signatures to factory slots. Zero means no match.
    if (runtime_type(module, token & 0xffffffu, "Func`1") && shape.take({1, 8})) return 1;
    if (runtime_type(module, token & 0xffffffu, "Func`2") && shape.take({2, 8, 8})) return 2;
    if (runtime_type(module, token & 0xffffffu, "Func`3") && shape.take({3, 8, 8, 8})) return 3;
    if (runtime_type(module, token & 0xffffffu, "Func`2") && shape.take({2, 8, 2})) return 4;
    if (runtime_type(module, token & 0xffffffu, "Func`3") && shape.take({3, 8, 8, 2})) return 5;
    return 0;
}

inline Type dynamic_func_type(const Module& module, uint32_t inputs) {
    for (uint32_t rid = 1; rid <= module.tables.count(27); ++rid) {
        Shape spec(module, module.tables.blob(module.tables.get(27, rid, 0)));
        if (dynamic_lambda_func(module, spec) == inputs + 1 && spec.end())
            return {Kind::Delegate, 0x1b000000u | rid};
    }
    return {};
}

inline bool dynamic_lambda_shape(const Module& module, Shape& shape) {
    uint32_t token;
    return shape.take({0x15, 0x12}) && shape.type_ref(token) &&
        dynamic_detail::named(module, token, "Expression`1", dynamic_detail::expressions) &&
        shape.take({1}) && dynamic_lambda_func(module, shape) != 0;
}

inline bool dynamic_binder_accepts(const Module& module, Type expected, Type actual) {
    if (expected.kind != Kind::DynamicHandle || actual.kind != Kind::Object ||
        expected == dynamic_detail::invoke_on_get) return false;
    const auto cls = module.classes.find(actual.token);
    if (cls == module.classes.end()) return false;
    const auto base = dynamic_type(module, cls->second.base);
    if (base == dynamic_detail::site_binder) return expected == base;
    return dynamic_assignable(dynamic_detail::meta_binder, base) && dynamic_assignable(expected, base);
}

inline bool dynamic_override(const Module& module, uint32_t method, const Signature& sig) {
    using namespace dynamic_detail;
    const auto row = method & 0xffffffu;
    if ((method >> 24) != 6 || !row || row > module.image.methods.size() ||
        !sig.instance) return false;
    const auto& definition = module.image.methods[row - 1];
    if ((definition.flags & 0x557u) != 0x46u) return false; // public virtual reuse-slot instance
    const auto type = dynamic_type(module, module.classes.at(module.owners.at(method)).base);
    const auto name = definition.name;
    const auto& args = sig.parameters;
    if (type == site_binder) return name == "Bind" && sig.result == expression &&
        args == std::vector<Type>{{Kind::ObjectArray}, parameter_view, label_target};
    if (sig.result != meta) return false;
    if (type == meta_binder) return name == "Bind" && args == std::vector<Type>{meta, metas};
    if ((type == delete_member && name == "FallbackDeleteMember") ||
        (type == convert_binder && name == "FallbackConvert") ||
        (type == get_member && name == "FallbackGetMember") ||
        (type == unary_binder && name == "FallbackUnaryOperation")) return args == std::vector<Type>{meta, meta};
    if ((type == binary_binder && name == "FallbackBinaryOperation") ||
        (type == set_member && name == "FallbackSetMember")) return args == std::vector<Type>{meta, meta, meta};
    if ((type == create_instance && name == "FallbackCreateInstance") ||
        (type == delete_index && name == "FallbackDeleteIndex") ||
        (type == get_index && name == "FallbackGetIndex") ||
        (type == invoke_binder && name == "FallbackInvoke") ||
        (type == invoke_member && (name == "FallbackInvokeMember" || name == "FallbackInvoke")))
        return args == std::vector<Type>{meta, metas, meta};
    return type == set_index && name == "FallbackSetIndex" &&
        args == std::vector<Type>{meta, metas, meta, meta};
}

bool bind_dynamic(const BindingRequest& request, Call& result);
bool bind_dynamic_field(const Module& module, uint32_t token, Call& result);

class StringPool;
class Storage;
struct ExpressionProgram;

// Managed identities remain in their original pools. Runtime types use the
// same local TypeDef / primitive IDs that Object.GetType exposes internally.
struct DynamicValue {
    uint32_t bits = 0;
    Kind kind = Kind::Null;
    uint32_t type = 0;
    bool value_type = false;
};

class DynamicObjects final {
public:
    static constexpr uint32_t local_ctor = 200;
    static constexpr uint32_t tree_operation = 300;
    static constexpr uint32_t bind_site = 99;
    static constexpr uint32_t create_site = 150;
    static constexpr uint32_t create_untyped = 151;
    static constexpr uint32_t invoke_target = 152;
    static constexpr uint32_t is_internal_frame = 153;
    static constexpr uint32_t cache_target = 154;
    static constexpr uint32_t compile_lambda = 155; // plus the number of int parameters
    static constexpr uint32_t compile_inferred = 158;
    static constexpr uint32_t make_document = 159;
    static constexpr uint32_t compile_predicate = 160; // plus one or two parameters
    static constexpr uint32_t explicit_lambda = 550;
    static constexpr uint32_t empty_array = 600; // add exact dynamic element token
    ExpressionProgram compile(uint32_t id, uint32_t inputs, const Storage& storage, bool predicate = false);
    void attach_binder(uint32_t id, uint32_t object);
    void cache_rule(uint32_t binder, uint32_t rule);
    uint32_t custom_receiver(uint32_t site, uint32_t& rule);
    std::pair<uint32_t, uint32_t> custom_parameters(StringPool& strings);
    uint32_t bind_constant(uint32_t site, uint32_t label, uint32_t expression, int32_t value);
    DynamicValue return_value(uint32_t expression, uint32_t label) const;
    uint32_t make_site(Type type, uint32_t binder);
    uint32_t target(uint32_t site) const;
    void set_target(uint32_t site, uint32_t target_id);
    DynamicValue invoke_rule(uint32_t target_id, uint32_t site, DynamicValue left,
                             DynamicValue right, StringPool& strings);
    struct Dispatch {
        std::string name;
        std::vector<uint32_t> arguments;
    };
    Dispatch dispatch(uint32_t op, uint32_t binder, uint32_t target, const std::vector<DynamicValue>& args);
    bool equal_call_info(uint32_t lhs, uint32_t rhs, StringPool& strings) const;
    uint32_t hash_call_info(uint32_t id, StringPool& strings) const;
    bool is_forward(uint32_t op) const;
    uint32_t bind_site_expression(uint32_t receiver, DynamicValue item, uint32_t view, uint32_t label,
                                  StringPool& strings);
    uint32_t new_array(Type element, int32_t count);
    int32_t length(uint32_t id) const;
    uint32_t get(uint32_t id, int32_t index) const;
    void set(uint32_t id, int32_t index, uint32_t value);
    bool instance(uint32_t id, Type target) const;
    const std::vector<uint32_t>* member_names_view(uint32_t id) const {
        const auto& value = node(id);
        return value.form == Form::MemberNames ? &value.names : nullptr;
    }
    DynamicValue invoke_default(uint32_t op, DynamicValue receiver, uint32_t expression_id);
    DynamicValue invoke(uint32_t op, uint32_t receiver, const std::vector<DynamicValue>& args,
                        StringPool& strings);
    void append_roots(std::vector<uint64_t>& roots, uint32_t id) const;

private:
    enum class Form { Expression, Custom, Instance, TypeTest, Merge, Meta, CallInfo, Names, Argument,
                      Binder, Array, MemberNames, Expando, Site, Target };
    struct Compiler;
    struct Node {
        Form form;
        uint32_t left = 0;
        uint32_t right = 0;
        uint32_t type = 0;
        uint32_t operation = 0;
        DynamicValue value{};
        bool has_value = false;
        bool value_type = false;
        std::vector<uint32_t> names{};
        Type identity{};
        uint32_t flags = 0;
        uint32_t name = 0;
        uint32_t context = 0;
    };
    uint32_t add(Node node);
    DynamicValue tree(uint32_t op, uint32_t receiver, const std::vector<DynamicValue>& args);
    DynamicValue control(uint32_t op, uint32_t receiver, const std::vector<DynamicValue>& args);
    const Node& node(uint32_t id) const;
    uint32_t empty();
    uint32_t to_expression(uint32_t id);
    uint32_t create_binder(Type identity, const std::vector<DynamicValue>& args, StringPool& strings);
    uint32_t bind(uint32_t binder, uint32_t target, uint32_t other, StringPool& strings,
                  uint32_t assigned = 0, uint32_t suggestion = 0);
    void charge(size_t cost);
    std::vector<uint32_t> binders_;
    std::map<uint32_t, uint32_t> updates_;
    std::map<std::tuple<uint32_t, uint32_t, Kind, Kind>, uint32_t> site_rules_;
    uint32_t update_label_ = 0;
    uint32_t empty_ = 0;
    uint32_t empty_metas_ = 0;
    uint32_t empty_strings_ = 0;
    std::map<uint32_t, uint32_t> empty_arrays_;
    size_t remaining_ = 1u << 20;
    std::deque<Node> nodes_;
};

}  // namespace novaclr::vm::typed
#endif
