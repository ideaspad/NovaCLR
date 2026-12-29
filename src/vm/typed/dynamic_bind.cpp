#include "vm/typed/dynamic_bind.h"
#include "vm/typed/arithmetic.h"
#include "vm/typed/expression_program.h"
#include "vm/typed/storage.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <set>
#include <tuple>

namespace novaclr::vm::typed {
namespace {
using namespace dynamic_detail;

enum Op : uint32_t {
    Constant = 1, Value, ExpressionType, NodeType, Empty, TypeRule, InstanceRule,
    ExpressionRule, Merge, ToExpression, Meta, Create, HasValue, LimitType,
    RuntimeType, Expression, Restrictions, CallInfo, Count, Names, NameCount, Name,
    EmptyMetas, Combine, Argument, BinderOperation, BinderType, Explicit, BinderName,
    BinderCallInfo, IgnoreCase, InvokeOnGet, ReturnType, Bind, Fallback, Operand, Left, Right,
    MemberSource, Expando, ProviderMeta, MemberNames, MemberCount,
    DefaultMeta, DefaultNames, DefaultTry, BinderBind, Defer, UpdateExpression, GotoKind,
    InvokeFallback, EmptyStrings, CallInfoEquals, CallInfoHash, Parameter, Label, ParameterView,
    Test, IfTrue, IfFalse, GotoValue, GotoTarget, TypeOperand, SiteTarget, SiteBinder,
    SiteUpdate, UpdateLabel, LabelName, LabelType, BindDelegate, Factory = 100
};

enum TreeOp : uint32_t {
    TreeConstant = DynamicObjects::tree_operation, TreeDefault, TreeEmpty, TreeParameter,
    TreeName, TreeByRef, TreeBody, TreeParameters, TreeReturn, TreeTail, TreeCount, TreeItem,
    TreeCondition, TreeBinary, TreeUnary, TreeCanReduce, TreeReduce, TreeLifted, TreeLiftedNull,
    TreeTypeIs, TreeTypeEqual, TreeLambda, TreeLambda0, TreeLambda1, TreeLambda2,
    TreePredicate1, TreePredicate2,
    TreeUpdateUnary, TreeUpdateBinary, TreeUpdateCondition,
    TreeBlock, TreeTypedBlock, TreeSimpleBlock, TreeBlockResult, TreeUpdateBlock, TreeAssign, TreeVariable,
    TreeIfThen, TreeIfThenElse, TreeLabelTarget, TreeLabel, TreeLabelUpdate,
    TreeGoto, TreeReturnJump, TreeBreak, TreeContinue, TreeMakeGoto, TreeUpdateJump,
    TreeLoop, TreeLoopUpdate, TreeContinueLabel, TreeRuntimeVariables, TreeRuntimeUpdate,
    TreeInvoke, TreeInvokeUpdate, TreeArgCount, TreeGetArg,
    TreeCase, TreeCaseUpdate, TreeSwitch, TreeTypedSwitch, TreeSwitchUpdate, TreeSwitchDefault, TreeUpdateType,
    TreeReduceChecked = 380, TreeReduceExtensions, TreeMethod, TreeConversion,
    TreeReferenceEqual, TreeReferenceNotEqual, TreeTypedCondition,
    TreeThrow, TreeRethrow, TreeUpdateLambda0, TreeUpdateLambda1, TreeUpdateLambda2,
    TreeUpdatePredicate1, TreeUpdatePredicate2,
    TreeOperator = 400,
    TreeDebug = 500, TreeClearDebug, TreeDocument, TreeLanguage, TreeVendor, TreeDocumentType,
    TreeStartLine, TreeStartColumn, TreeEndLine, TreeEndColumn, TreeIsClear,
    TreeCatchType = 520, TreeCatchVariable, TreeMakeCatch, TreeUpdateCatch,
    TreeCatchTest, TreeCatchFilter, TreeTry, TreeFinally, TreeFault, TreeTryFinally, TreeMakeTry,
    TreeTryUpdate, TreeCleanup, TreeFaultBody, TreeNewInit, TreeNewBounds, TreeUpdateArray, TreeLength,
    TreeArrayIndex, TreeAccess, TreeCallIndex, TreeUpdateIndex, TreeQuote
};

struct Operator {
    std::string_view name;
    uint32_t code; // System.Linq.Expressions.ExpressionType
    uint8_t operands;
    uint8_t underlying = 255; // Compound assignments reduce to this built-in operator.
};
constexpr Operator tree_operators[] = {
    {"Add", 0, 2}, {"AddChecked", 1, 2}, {"And", 2, 2}, {"AndAlso", 3, 2},
    {"Convert", 10, 1}, {"ConvertChecked", 11, 1}, {"Divide", 12, 2}, {"Equal", 13, 2},
    {"ExclusiveOr", 14, 2}, {"GreaterThan", 15, 2}, {"GreaterThanOrEqual", 16, 2},
    {"LeftShift", 19, 2}, {"LessThan", 20, 2}, {"LessThanOrEqual", 21, 2},
    {"Modulo", 25, 2}, {"Multiply", 26, 2}, {"MultiplyChecked", 27, 2}, {"Negate", 28, 1},
    {"UnaryPlus", 29, 1}, {"NegateChecked", 30, 1}, {"Not", 34, 1}, {"NotEqual", 35, 2},
    {"Or", 36, 2}, {"OrElse", 37, 2}, {"RightShift", 41, 2}, {"Subtract", 42, 2},
    {"SubtractChecked", 43, 2}, {"Decrement", 49, 1}, {"Increment", 54, 1},
    {"OnesComplement", 82, 1}, {"IsTrue", 83, 1}, {"IsFalse", 84, 1},
    {"Coalesce", 7, 2}, {"TypeAs", 44, 1}, {"Unbox", 62, 1},
    {"AddAssign", 63, 2, 0}, {"AndAssign", 64, 2, 2}, {"DivideAssign", 65, 2, 12},
    {"ExclusiveOrAssign", 66, 2, 14}, {"LeftShiftAssign", 67, 2, 19}, {"ModuloAssign", 68, 2, 25},
    {"MultiplyAssign", 69, 2, 26}, {"OrAssign", 70, 2, 36}, {"RightShiftAssign", 72, 2, 41},
    {"SubtractAssign", 73, 2, 42}, {"AddAssignChecked", 74, 2, 1},
    {"MultiplyAssignChecked", 75, 2, 27}, {"SubtractAssignChecked", 76, 2, 43},
    {"PreIncrementAssign", 77, 1, 54}, {"PreDecrementAssign", 78, 1, 49},
    {"PostIncrementAssign", 79, 1, 54}, {"PostDecrementAssign", 80, 1, 49}
};

const Operator* tree_operator(uint32_t code) {
    for (const auto& item : tree_operators) if (item.code == code) return &item;
    return nullptr;
}

bool exact(const Module& module, Shape& shape, std::string_view name, bool expr = false) {
    uint32_t token;
    return shape.type_ref(token) && named(module, token, name, expr ? expressions : "System.Dynamic");
}

bool collection(Shape shape) {
    return shape.take({0x15, 0x12}) && shape.runtime("ReadOnlyCollection`1", "System.Collections.ObjectModel") &&
           shape.end({1, 0x0e});
}

bool parameter_collection(const Module& m, Shape& s) {
    return dynamic_parameter_view(m, s);
}

// Keep the exact metadata type of each optional argument. A null MethodInfo
// selects intrinsic operator resolution. A non-null method requires a separate
// user-defined operator implementation and must never silently fall back.
template<class Match>
bool bind_operator_overload(Type owner, std::string_view name, const Match& match) {
    constexpr Type method{Kind::MethodInfo}, boolean{Kind::Boolean}, rt{Kind::RuntimeType}, code{Kind::I32};
    if (owner == unary_expression || owner == binary_expression) {
        if (name == "get_Method") return match(method, TreeMethod);
        if (name == "get_Conversion" && owner == binary_expression) return match(lambda_expr, TreeConversion);
        if (name == "get_CanReduce") return match(boolean, TreeCanReduce);
        if (name == "Reduce") return match(expression, TreeReduce);
    }
    if (owner != expression) return false;
    if (name == "Condition")
        return match(conditional_expr, TreeTypedCondition, {expression, expression, expression, rt});
    if (name == "ReferenceEqual" || name == "ReferenceNotEqual")
        return match(binary_expression, name == "ReferenceEqual" ? TreeReferenceEqual : TreeReferenceNotEqual,
                     {expression, expression});
    if (name == "Coalesce") return match(binary_expression, TreeOperator + 7, {expression, expression, lambda_expr});
    if (name == "MakeBinary")
        return match(binary_expression, TreeBinary, {code, expression, expression, boolean, method}) ||
               match(binary_expression, TreeBinary, {code, expression, expression, boolean, method, lambda_expr});
    if (name == "MakeUnary") return match(unary_expression, TreeUnary, {code, expression, rt, method});
    for (const auto& item : tree_operators) {
        if (name != item.name || item.code == 44 || item.code == 62) continue;
        const auto op = TreeOperator + item.code;
        if (item.code == 10 || item.code == 11) return match(unary_expression, op, {expression, rt, method});
        if (item.operands == 1) return match(unary_expression, op, {expression, method});
        if (item.code == 13 || item.code == 15 || item.code == 16 ||
            item.code == 20 || item.code == 21 || item.code == 35)
            return match(binary_expression, op, {expression, expression, boolean, method});
        return match(binary_expression, op, {expression, expression, method}) ||
               (item.underlying != 255 && match(binary_expression, op, {expression, expression, method, lambda_expr}));
    }
    return false;
}

bool bind_control(const BindingRequest& r, Type owner, Call& result) {
    const auto& m = r.module;
    const auto name = r.name;
    constexpr Type rt{Kind::RuntimeType}, str{Kind::String}, integer{Kind::I32};
    // Keep IEnumerable<T> separate from T[]. Its runtime inputs may be
    // snapshots returned by another expression or the caller's own array.
    const auto match = [&](Type out, uint32_t operation, std::initializer_list<Type> inputs = {}) {
        auto s = r.shape;
        const bool instance = owner != expression;
        if (!s.take({static_cast<uint8_t>(instance ? 0x20 : 0), static_cast<uint8_t>(inputs.size())}))
            return false;
        const auto consume = [&](Type type) {
            if (type == Type{Kind::MethodInfo}) return s.take({0x12}) && s.runtime("MethodInfo", "System.Reflection");
            if (type == Type{Kind::Boolean}) return s.take({2});
            if (type == Type{Kind::GuidValue}) return s.take({0x11}) && s.runtime("Guid");
            if (type == integer && (operation == TreeBinary || operation == TreeUnary))
                return s.take({0x11}) && exact(m, s, "ExpressionType", true);
            if (type == integer) return operation == TreeMakeGoto ?
                s.take({0x11}) && exact(m, s, "GotoExpressionKind", true) : s.take({8});
            if (type == str) return s.take({0x0e});
            if (type == rt) return s.take({0x12}) && s.runtime("Type");
            if (type == expression_view) return dynamic_expression_view(m, s);
            if (type == parameter_view) return dynamic_parameter_view(m, s);
            if (type == case_view) return dynamic_case_view(m, s);
            if (type == handler_view) return dynamic_handler_view(m, s);
            if (type == parameter_sequence || type == expression_sequence || type == case_sequence ||
                type == handler_sequence) {
                if (!s.take({0x15, 0x12}) || !s.runtime("IEnumerable`1", "System.Collections.Generic") ||
                    !s.take({1})) return false;
                type = type == expression_sequence ? expression : type == case_sequence ? switch_case :
                       type == handler_sequence ? handler : parameter_expr;
            } else if (type == expression_array || type == dynamic_detail::parameters || type == case_array ||
                       type == handler_array) {
                if (!s.take({0x1d})) return false;
                type = dynamic_element(type);
            }
            uint32_t token;
            return s.take({0x12}) && s.type_ref(token) && dynamic_type(m, token) == type;
        };
        if (!consume(out)) return false;
        for (const auto type : inputs) if (!consume(type)) return false;
        if (!s.end()) return false;
        result = {{out, inputs, instance}, instance ? owner : Type{}, r.token, Builtin::Dynamic, operation};
        if (out.kind == Kind::Boolean) result.signature.result = integer;
        for (auto& parameter : result.signature.parameters)
            if (parameter.kind == Kind::Boolean) parameter = integer;
        return true;
    };
    if (bind_operator_overload(owner, name, match)) return true;
#include "vm/typed/expression_forms_bind.inc"
    if (owner == switch_case) {
        if (name == "get_Body") return match(expression, TreeBody);
        if (name == "get_TestValues") return match(expression_view, TreeParameters);
        if (name == "Update") return match(switch_case, TreeCaseUpdate, {expression_sequence, expression});
    }
    if (owner == switch_expr) {
        if (name == "get_SwitchValue") return match(expression, TreeBody);
        if (name == "get_Cases") return match(case_view, TreeParameters);
        if (name == "get_DefaultBody") return match(expression, TreeSwitchDefault);
        if (name == "get_Comparison") return match({Kind::MethodInfo}, TreeMethod);
        if (name == "Update")
            return match(switch_expr, TreeSwitchUpdate, {expression, case_sequence, expression});
    }
    constexpr Type guid{Kind::GuidValue};
    if (owner == symbol_document) {
        if (name == "get_FileName") return match(str, TreeName);
        if (name == "get_Language") return match(guid, TreeLanguage);
        if (name == "get_LanguageVendor") return match(guid, TreeVendor);
        if (name == "get_DocumentType") return match(guid, TreeDocumentType);
    }
    if (owner == debug_expression) {
        if (name == "get_Document") return match(symbol_document, TreeDocument);
        if (name == "get_StartLine") return match(integer, TreeStartLine);
        if (name == "get_StartColumn") return match(integer, TreeStartColumn);
        if (name == "get_EndLine") return match(integer, TreeEndLine);
        if (name == "get_EndColumn") return match(integer, TreeEndColumn);
        if (name == "get_IsClear") return match({Kind::Boolean}, TreeIsClear);
    }
    if (owner == expression) {
        if (name == "SwitchCase") return match(switch_case, TreeCase, {expression, expression_array}) ||
            match(switch_case, TreeCase, {expression, expression_sequence});
        if (name == "Switch") {
            if (match(switch_expr, TreeSwitch, {expression, case_array}) ||
                match(switch_expr, TreeSwitch, {expression, expression, case_array})) return true;
            for (const auto sequence : {case_array, case_sequence}) {
                constexpr Type method{Kind::MethodInfo};
                if (match(switch_expr, TreeSwitch, {expression, expression, method, sequence}) ||
                    match(switch_expr, TreeTypedSwitch, {rt, expression, expression, method, sequence})) return true;
            }
            return false;
        }
        if (name == "Throw") return match(unary_expression, TreeThrow, {expression}) ||
            match(unary_expression, TreeThrow, {expression, rt});
        if (name == "Rethrow") return match(unary_expression, TreeRethrow) ||
            match(unary_expression, TreeRethrow, {rt});
        if (name == "SymbolDocument")
            return match(symbol_document, DynamicObjects::make_document, {str}) ||
                match(symbol_document, DynamicObjects::make_document, {str, guid}) ||
                match(symbol_document, DynamicObjects::make_document, {str, guid, guid}) ||
                match(symbol_document, DynamicObjects::make_document, {str, guid, guid, guid});
        if (name == "DebugInfo")
            return match(debug_expression, TreeDebug, {symbol_document, integer, integer, integer, integer});
        if (name == "ClearDebugInfo") return match(debug_expression, TreeClearDebug, {symbol_document});
        if (name == "Variable") return match(parameter_expr, TreeVariable, {rt}) ||
            match(parameter_expr, TreeVariable, {rt, str});
        if (name == "Assign") return match(binary_expression, TreeAssign, {expression, expression});
        if (name == "IfThen") return match(conditional_expr, TreeIfThen, {expression, expression});
        if (name == "IfThenElse")
            return match(conditional_expr, TreeIfThenElse, {expression, expression, expression});
        if (name == "Block") {
            for (const auto type : {expression_array, expression_sequence}) {
                if (match(block_expr, TreeBlock, {type}) ||
                    match(block_expr, TreeTypedBlock, {rt, type}) ||
                    match(block_expr, TreeBlock, {parameter_sequence, type}) ||
                    match(block_expr, TreeTypedBlock, {rt, parameter_sequence, type})) return true;
            }
            return match(block_expr, TreeSimpleBlock, {expression, expression}) ||
                match(block_expr, TreeSimpleBlock, {expression, expression, expression}) ||
                match(block_expr, TreeSimpleBlock, {expression, expression, expression, expression}) ||
                match(block_expr, TreeSimpleBlock, {expression, expression, expression, expression, expression});
        }
        if (name == "Label") return match(label_target, TreeLabelTarget) ||
            match(label_target, TreeLabelTarget, {str}) || match(label_target, TreeLabelTarget, {rt, str}) ||
            match(label_expr, TreeLabel, {label_target}) || match(label_expr, TreeLabel, {label_target, expression});
        if (name == "MakeGoto")
            return match(goto_expression, TreeMakeGoto, {integer, label_target, expression, rt});
        if (name == "Break" || name == "Continue" || name == "Goto" || name == "Return") {
            const auto jump = name == "Goto" ? TreeGoto : name == "Return" ? TreeReturnJump :
                              name == "Break" ? TreeBreak : TreeContinue;
            return match(goto_expression, jump, {label_target}) ||
                match(goto_expression, jump, {label_target, rt}) ||
                (jump != TreeContinue && (match(goto_expression, jump, {label_target, expression}) ||
                 match(goto_expression, jump, {label_target, expression, rt})));
        }
        if (name == "Loop") return match(loop_expr, TreeLoop, {expression}) ||
            match(loop_expr, TreeLoop, {expression, label_target}) ||
            match(loop_expr, TreeLoop, {expression, label_target, label_target});
        if (name == "RuntimeVariables") return match(runtime_variables, TreeRuntimeVariables, {parameters}) ||
            match(runtime_variables, TreeRuntimeVariables, {parameter_sequence});
        if (name == "Invoke") return match(invocation_expr, TreeInvoke, {expression, expression_array}) ||
            match(invocation_expr, TreeInvoke, {expression, expression_sequence});
    } else if (owner == block_expr) {
        if (name == "get_Expressions") return match(expression_view, TreeBody);
        if (name == "get_Variables") return match(parameter_view, TreeParameters);
        if (name == "get_Result") return match(expression, TreeBlockResult);
        if (name == "Update") return match(block_expr, TreeUpdateBlock, {parameter_sequence, expression_sequence});
    } else if (owner == label_expr) {
        if (name == "get_Target") return match(label_target, GotoTarget);
        if (name == "get_DefaultValue") return match(expression, GotoValue);
        if (name == "Update") return match(label_expr, TreeLabelUpdate, {label_target, expression});
    } else if (owner == goto_expression && name == "Update") {
        return match(goto_expression, TreeUpdateJump, {label_target, expression});
    } else if (owner == loop_expr) {
        if (name == "get_Body") return match(expression, TreeBody);
        if (name == "get_BreakLabel") return match(label_target, GotoTarget);
        if (name == "get_ContinueLabel") return match(label_target, TreeContinueLabel);
        if (name == "Update") return match(loop_expr, TreeLoopUpdate, {label_target, label_target, expression});
    } else if (owner == runtime_variables) {
        if (name == "get_Variables") return match(parameter_view, TreeParameters);
        if (name == "Update") return match(runtime_variables, TreeRuntimeUpdate, {parameter_sequence});
    } else if (owner == invocation_expr) {
        if (name == "get_Expression") return match(expression, TreeBody);
        if (name == "get_Arguments") return match(expression_view, TreeParameters);
        if (name == "get_ArgumentCount") return match(integer, TreeArgCount);
        if (name == "GetArgument") return match(expression, TreeGetArg, {integer});
        if (name == "Update") return match(invocation_expr, TreeInvokeUpdate, {expression, expression_sequence});
    } else if (owner == type_binary_expr && name == "Update") {
        return match(type_binary_expr, TreeUpdateType, {expression});
    }
    return false;
}

bool bind_tree(const BindingRequest& r, Type owner, Call& result) {
    const auto& m = r.module;
    const auto name = r.name;
    auto s = r.shape;
    constexpr Type rt{Kind::RuntimeType}, integer{Kind::I32}, str{Kind::String};
    const auto bind = [&](uint32_t id, Type out, std::initializer_list<Type> args = {}, bool instance = false) {
        result = {{out, args, instance}, instance ? owner : Type{}, r.token, Builtin::Dynamic, id};
        return true;
    };
    const auto cls = [&](std::string_view type) {
        return s.take({0x12}) && exact(m, s, type, true);
    };
    if (owner == expression && name == "Lambda") {
        uint32_t operation = TreeLambda;
        if (r.instantiated) {
            if (r.method_arity != 1 || r.method_argument_tag != 0x15 ||
                (r.method_argument_token >> 24) != 43) return false;
            const auto row = r.method_argument_token & 0xffffffu;
            if (!row || row > m.tables.count(43) ||
                m.tables.get(43, row, 0) != ((r.token & 0xffffffu) << 1 | 1u)) return false;
            Shape spec(m, m.tables.blob(m.tables.get(43, row, 1)));
            if (!spec.take({0x0a, 1})) return false;
            const auto count = dynamic_lambda_func(m, spec);
            if (!count || !spec.end() || !s.take({0x10, 1})) return false;
            operation += count;
        } else if (!s.take({0})) return false;
        const auto count = s.take({2}) ? 2 : s.take({3}) ? 3 : s.take({4}) ? 4 : 0;
        if (!count) return false;
        if (r.instantiated) {
            if (!s.take({0x15}) || !cls("Expression`1") || !s.take({1, 0x1e, 0})) return false;
        } else if (!cls("LambdaExpression")) return false;
        if (!cls("Expression")) return false;
        const bool named_lambda = count > 2 && s.take({0x0e});
        const bool tail = count == 4 || (count == 3 && !named_lambda);
        if ((count == 4 && !named_lambda) || (tail && !s.take({2}))) return false;
        const bool array = !named_lambda && s.take({0x1d});
        if (!array && (!s.take({0x15, 0x12}) || !s.runtime("IEnumerable`1", "System.Collections.Generic") ||
                       !s.take({1}))) return false;
        if (!cls("ParameterExpression") || !s.end()) return false;
        const auto sequence = array ? dynamic_detail::parameters : parameter_sequence;
        if (count == 2) return bind(operation, lambda_expr, {expression, sequence});
        if (count == 3) return bind(operation, lambda_expr, {expression, named_lambda ? str : integer, sequence});
        return bind(operation, lambda_expr, {expression, str, integer, sequence});
    }
    if (r.instantiated) return false;
    if (owner == expression) {
        if (name == "Constant" && s.take({0, 2}) && cls("ConstantExpression") &&
            s.take({0x1c, 0x12}) && s.runtime("Type") && s.end())
            return bind(TreeConstant, constant_expression, {{Kind::Object}, rt});
        if (name == "Parameter" && s.take({0, 2}) && cls("ParameterExpression") &&
            s.take({0x12}) && s.runtime("Type") && s.end({0x0e}))
            return bind(TreeParameter, parameter_expr, {rt, str});
        if (name == "Default" && s.take({0, 1}) && cls("DefaultExpression") &&
            s.take({0x12}) && s.runtime("Type") && s.end()) return bind(TreeDefault, default_expr, {rt});
        if (name == "Empty" && s.take({0, 0}) && cls("DefaultExpression") && s.end())
            return bind(TreeEmpty, default_expr);
        if (name == "get_CanReduce" && s.end({0x20, 0, 2})) return bind(TreeCanReduce, integer, {}, true);
        if ((name == "Reduce" || name == "ReduceAndCheck" || name == "ReduceExtensions") &&
            s.take({0x20, 0}) && cls("Expression") && s.end())
            return bind(name == "Reduce" ? TreeReduce : name == "ReduceAndCheck" ? TreeReduceChecked :
                        TreeReduceExtensions, expression, {}, true);
        if (name == "Condition" && s.take({0, 3}) && cls("ConditionalExpression") &&
            cls("Expression") && cls("Expression") && cls("Expression") && s.end())
            return bind(TreeCondition, conditional_expr, {expression, expression, expression});
        if ((name == "TypeIs" || name == "TypeEqual") && s.take({0, 2}) && cls("TypeBinaryExpression") &&
            cls("Expression") && s.take({0x12}) && s.runtime("Type") && s.end())
            return bind(name == "TypeIs" ? TreeTypeIs : TreeTypeEqual, type_binary_expr, {expression, rt});
        if (name == "MakeBinary" && s.take({0, 3}) && cls("BinaryExpression") && s.take({0x11}) &&
            exact(m, s, "ExpressionType", true) && cls("Expression") && cls("Expression") && s.end())
            return bind(TreeBinary, binary_expression, {integer, expression, expression});
        if (name == "MakeUnary" && s.take({0, 3}) && cls("UnaryExpression") && s.take({0x11}) &&
            exact(m, s, "ExpressionType", true) && cls("Expression") && s.take({0x12}) &&
            s.runtime("Type") && s.end()) return bind(TreeUnary, unary_expression, {integer, expression, rt});
        for (const auto& item : tree_operators) {
            if (item.name != name) continue;
            const bool binary = item.operands == 2;
            const bool conversion = item.code == 10 || item.code == 11 || item.code == 44 || item.code == 62;
            if (!s.take({0, static_cast<uint8_t>(binary || conversion ? 2 : 1)}) ||
                !cls(binary ? "BinaryExpression" : "UnaryExpression") || !cls("Expression")) return false;
            if (binary && cls("Expression") && s.end())
                return bind(TreeOperator + item.code, binary_expression, {expression, expression});
            if (conversion && s.take({0x12}) && s.runtime("Type") && s.end())
                return bind(TreeOperator + item.code, unary_expression, {expression, rt});
            if (!binary && !conversion && s.end()) return bind(TreeOperator + item.code, unary_expression, {expression});
            return false;
        }
    }
    if (owner == parameter_expr || owner == lambda_expr) {
        if (name == "get_Name" && s.end({0x20, 0, 0x0e})) return bind(TreeName, str, {}, true);
        if (owner == parameter_expr && name == "get_IsByRef" && s.end({0x20, 0, 2}))
            return bind(TreeByRef, integer, {}, true);
        if (owner == lambda_expr) {
            if (name == "get_Body" && s.take({0x20, 0}) && cls("Expression") && s.end())
                return bind(TreeBody, expression, {}, true);
            if (name == "get_TailCall" && s.end({0x20, 0, 2})) return bind(TreeTail, integer, {}, true);
            if (name == "get_ReturnType" && s.take({0x20, 0, 0x12}) && s.runtime("Type") && s.end())
                return bind(TreeReturn, rt, {}, true);
            if (name == "get_Parameters" && s.take({0x20, 0}) && parameter_collection(m, s) && s.end())
                return bind(TreeParameters, parameter_view, {}, true);
        }
    }
    if (owner == unary_expression || owner == binary_expression) {
        if (name == "get_IsLifted" && s.end({0x20, 0, 2})) return bind(TreeLifted, integer, {}, true);
        if (name == "get_IsLiftedToNull" && s.end({0x20, 0, 2})) return bind(TreeLiftedNull, integer, {}, true);
        if (name == "Update" && owner == unary_expression && s.take({0x20, 1}) &&
            cls("UnaryExpression") && cls("Expression") && s.end())
            return bind(TreeUpdateUnary, unary_expression, {expression}, true);
        if (name == "Update" && owner == binary_expression && s.take({0x20, 3}) &&
            cls("BinaryExpression") && cls("Expression") && cls("LambdaExpression") && cls("Expression") && s.end())
            return bind(TreeUpdateBinary, binary_expression, {expression, lambda_expr, expression}, true);
    }
    if (owner == conditional_expr && name == "Update" && s.take({0x20, 3}) &&
        cls("ConditionalExpression") && cls("Expression") && cls("Expression") && cls("Expression") && s.end())
        return bind(TreeUpdateCondition, conditional_expr, {expression, expression, expression}, true);
    return false;
}

[[noreturn]] void invalid(const char* reason) { throw StorageError{6, reason}; }
void require(uint32_t id) {
    if (!id) invalid("System.ArgumentNullException");
}

void check_operation(Type identity, uint32_t op) {
    const bool allowed = identity == binary_binder
        ? op == 0 || op == 2 || (op >= 12 && op <= 16) || (op >= 19 && op <= 21) ||
          op == 25 || op == 26 || op == 35 || op == 36 || op == 39 || op == 41 || op == 42 ||
          op == 52 || (op >= 63 && op <= 73)
        : op == 28 || op == 29 || op == 34 || op == 49 || op == 52 || op == 54 || (op >= 82 && op <= 84);
    if (!allowed) invalid("System.ArgumentException");
}

struct FactoryDesc {
    std::string_view name;
    Type type;
    uint32_t flags;
};

// Only flags consumed by this C# binder participate in its cache key.
constexpr FactoryDesc factories[] = {
    {"BinaryOperation", binary_binder, 9}, {"UnaryOperation", unary_binder, 1}, {"Convert", convert_binder, 49},
    {"GetMember", get_member, 64}, {"SetMember", set_member, 129}, {"GetIndex", get_index, 0},
    {"SetIndex", set_index, 129}, {"Invoke", invoke_binder, 256}, {"InvokeMember", invoke_member, 262},
    {"InvokeConstructor", constructor, 0}, {"IsEvent", is_event, 0},
    {"CreateInstance", create_instance, 0}, {"DeleteMember", delete_member, 0}, {"DeleteIndex", delete_index, 0}
};

bool binder_factory(const BindingRequest& r, Call& result) {
    auto s = r.shape;
    const auto& m = r.module;
    constexpr Type i32{Kind::I32}, rt{Kind::RuntimeType}, str{Kind::String};
    const auto parent = 0x01000000u | (r.parent >> 3);
    uint32_t token;
    if (r.name == "Create" && csharp(m, parent, "CSharpArgumentInfo") && s.take({0, 2, 0x12}) &&
        s.type_ref(token) && csharp(m, token, "CSharpArgumentInfo") && s.take({0x11}) &&
        s.type_ref(token) && csharp(m, token, "CSharpArgumentInfoFlags") && s.end({0x0e})) {
        result = {{argument, {i32, str}, false}, {}, r.token, Builtin::Dynamic, Argument};
        return true;
    }
    if (!csharp(m, parent, "Binder")) return false;
    for (const auto& item : factories) {
        if (item.type.token > is_event.token) continue;
        if (item.name != r.name) continue;
        const auto tag = item.type;
        const bool operation = tag == binary_binder || tag == unary_binder;
        const bool member = tag == get_member || tag == set_member || tag == invoke_member || tag == is_event;
        const uint8_t count = tag == invoke_member ? 5 : (operation || tag == get_member || tag == set_member) ? 4 : 3;
        if (!s.take({0, count, 0x12}) || !s.type_ref(token) ||
            !named(m, token, "CallSiteBinder", "System.Runtime.CompilerServices") ||
            !s.take({0x11}) || !s.type_ref(token) || !csharp(m, token, "CSharpBinderFlags")) return false;
        std::vector<Type> params{i32};
        if (operation) {
            if (!s.take({0x11}) || !exact(m, s, "ExpressionType", true)) return false;
            params.push_back(i32);
        } else if (member) {
            if (!s.take({0x0e})) return false;
            params.push_back(str);
            if (tag == invoke_member) {
                if (!s.take({0x15, 0x12}) || !s.runtime("IEnumerable`1", "System.Collections.Generic") ||
                    !s.take({1, 0x12}) || !s.runtime("Type")) return false;
                params.push_back({Kind::Null}); // generic method arguments are not projected
            }
        } else if (tag == convert_binder) {
            if (!s.take({0x12}) || !s.runtime("Type")) return false;
            params.push_back(rt);
        }
        if (!s.take({0x12}) || !s.runtime("Type")) return false;
        params.push_back(rt);
        if (tag != is_event && tag != convert_binder) {
            if (!s.take({0x15, 0x12}) || !s.runtime("IEnumerable`1", "System.Collections.Generic") ||
                !s.take({1, 0x12}) || !s.type_ref(token) || !csharp(m, token, "CSharpArgumentInfo")) return false;
            params.push_back(arguments);
        }
        if (!s.end()) return false;
        result = {{site_binder, std::move(params), false}, {}, r.token, Builtin::Dynamic, Factory + tag.token};
        return true;
    }
    return false;
}

bool bind_default(const BindingRequest& r, uint32_t parent, Call& result) {
    auto s = r.shape;
    const Type owner{Kind::Object, parent};
    if (r.name == ".ctor" && s.end({0x20, 0, 1})) {
        result = {{{}, {}, true}, owner, r.token, Builtin::ObjectCtor};
        return true;
    }
    if (r.name == "GetDynamicMemberNames" && s.take({0x20, 0, 0x15, 0x12}) &&
        s.runtime("IEnumerable`1", "System.Collections.Generic") && s.end({1, 0x0e})) {
        result = {{member_names, {}, true}, owner, r.token, Builtin::Dynamic, DefaultNames};
        return true;
    }
    if (r.name == "GetMetaObject" && s.take({0x20, 1, 0x12}) && exact(r.module, s, "DynamicMetaObject") &&
        s.take({0x12}) && exact(r.module, s, "Expression", true) && s.end()) {
        result = {{meta, {expression}, true}, owner, r.token, Builtin::Dynamic, DefaultMeta};
        return true;
    }
    struct Operation {
        std::string_view name;
        Type binder;
        bool array;
        bool value;
        bool output;
    };
    constexpr Operation operations[] = {
        {"GetMember", get_member, false, false, true}, {"SetMember", set_member, false, true, false},
        {"DeleteMember", delete_member, false, false, false}, {"GetIndex", get_index, true, false, true},
        {"SetIndex", set_index, true, true, false}, {"DeleteIndex", delete_index, true, false, false},
        {"Invoke", invoke_binder, true, false, true}, {"InvokeMember", invoke_member, true, false, true},
        {"CreateInstance", create_instance, true, false, true}, {"Convert", convert_binder, false, false, true},
        {"BinaryOperation", binary_binder, false, true, true}, {"UnaryOperation", unary_binder, false, false, true}
    };
    for (const auto& op : operations) {
        if (r.name != "Try" + std::string(op.name)) continue;
        const auto count = static_cast<uint8_t>(1 + op.array + op.value + op.output);
        if (!s.take({0x20, count, 2, 0x12}) || !exact(r.module, s, std::string(op.name) + "Binder")) return false;
        std::vector<Type> params{op.binder};
        if (op.array) {
            if (!s.take({0x1d, 0x1c})) return false;
            params.push_back({Kind::ObjectArray});
        }
        if (op.value) {
            if (!s.take({0x1c})) return false;
            params.push_back({Kind::Object});
        }
        if (op.output) {
            if (!s.take({0x10, 0x1c})) return false;
            params.push_back({Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Object)});
        }
        if (!s.end()) return false;
        result = {{{Kind::I32}, std::move(params), true}, owner, r.token, Builtin::Dynamic, DefaultTry};
        return true;
    }
    return false;
}

bool bind_operation(const BindingRequest& r, Type owner, Call& result) {
    const auto& m = r.module;
    if ((owner == site_binder || dynamic_assignable(meta_binder, owner)) && r.name == ".ctor") {
        auto s = r.shape;
        std::vector<Type> params;
        if (owner == meta_binder || owner == site_binder) {
            if (!s.end({0x20, 0, 1})) return false;
        } else if (owner == binary_binder || owner == unary_binder) {
            if (!s.take({0x20, 1, 1, 0x11}) || !exact(m, s, "ExpressionType", true) || !s.end()) return false;
            params = {{Kind::I32}};
        } else if (owner == convert_binder) {
            if (!s.take({0x20, 2, 1, 0x12}) || !s.runtime("Type") || !s.end({2})) return false;
            params = {{Kind::RuntimeType}, {Kind::I32}};
        } else if (owner == get_member || owner == set_member || owner == delete_member || owner == invoke_member) {
            const uint8_t count = owner == invoke_member ? 3 : 2;
            if (!s.take({0x20, count, 1, 0x0e, 2})) return false;
            params = {{Kind::String}, {Kind::I32}};
            if (owner == invoke_member) {
                if (!s.take({0x12}) || !exact(m, s, "CallInfo")) return false;
                params.push_back(call_info);
            }
            if (!s.end()) return false;
        } else {
            if (!s.take({0x20, 1, 1, 0x12}) || !exact(m, s, "CallInfo") || !s.end()) return false;
            params.push_back(call_info);
        }
        result = {{{}, std::move(params), true}, {Kind::Object, 0x01000000u | (r.parent >> 3)},
                  r.token, Builtin::Dynamic, DynamicObjects::local_ctor + owner.token};
        return true;
    }
    if (owner == invoke_member && r.name == "FallbackInvoke") {
        auto s = r.shape;
        if (!s.take({0x20, 3, 0x12}) || !exact(m, s, "DynamicMetaObject") ||
            !s.take({0x12}) || !exact(m, s, "DynamicMetaObject") ||
            !s.take({0x1d, 0x12}) || !exact(m, s, "DynamicMetaObject") ||
            !s.take({0x12}) || !exact(m, s, "DynamicMetaObject") || !s.end()) return false;
        result = {{meta, {meta, metas, meta}, true}, owner, r.token, Builtin::Dynamic, InvokeFallback};
        return true;
    }
    if ((dynamic_assignable(meta_binder, owner) || owner == site_binder) && r.name == "Bind") {
        auto s = r.shape;
        auto site = r.shape;
        if ((owner == meta_binder || owner == site_binder) &&
            site.take({0x20, 3, 0x12}) && exact(m, site, "Expression", true) &&
            site.take({0x1d, 0x1c}) && parameter_collection(m, site) && site.take({0x12}) &&
            exact(m, site, "LabelTarget", true) && site.end()) {
            result = {{expression, {{Kind::ObjectArray}, parameter_view, label_target}, true}, owner, r.token,
                      Builtin::Dynamic, DynamicObjects::bind_site};
            return true;
        }
        if (owner == site_binder || !s.take({0x20, 2, 0x12}) || !exact(m, s, "DynamicMetaObject") ||
            !s.take({0x12}) || !exact(m, s, "DynamicMetaObject") ||
            !s.take({0x1d, 0x12}) || !exact(m, s, "DynamicMetaObject") || !s.end()) return false;
        result = {{meta, {meta, metas}, true}, owner, r.token, Builtin::Dynamic, BinderBind};
        return true;
    }
    for (const auto& item : factories) {
        if (item.type == constructor || item.type == is_event) continue;
        const bool array = item.type == get_index || item.type == set_index ||
                           item.type == create_instance || item.type == delete_index ||
                           item.type == invoke_binder || item.type == invoke_member;
        const bool value = item.type == binary_binder || item.type == set_member || item.type == set_index;
        const bool forward = owner == meta;
        if (forward ? r.name != "Bind" + std::string(item.name) :
            (owner != item.type || r.name != "Fallback" + std::string(item.name))) continue;
        for (const bool suggestion : {false, true}) {
            if (forward && suggestion) break;
            auto s = r.shape;
            const uint8_t count = static_cast<uint8_t>(1 + array + value + suggestion);
            if (!s.take({0x20, count, 0x12}) || !exact(m, s, "DynamicMetaObject") || !s.take({0x12})) continue;
            std::vector<Type> params;
            if (forward) {
                if (!exact(m, s, std::string(item.name) + "Binder")) return false;
                params.push_back(item.type);
            } else {
                if (!exact(m, s, "DynamicMetaObject")) return false;
                params.push_back(meta);
            }
            if (array) {
                if (!s.take({0x1d, 0x12}) || !exact(m, s, "DynamicMetaObject")) return false;
                params.push_back(metas);
            }
            if (value) {
                if (!s.take({0x12}) || !exact(m, s, "DynamicMetaObject")) return false;
                params.push_back(meta);
            }
            if (suggestion) {
                if (!s.take({0x12}) || !exact(m, s, "DynamicMetaObject")) return false;
                params.push_back(meta);
            }
            if (!s.end()) return false;
            result = {{meta, std::move(params), true}, owner, r.token, Builtin::Dynamic, forward ? Bind : Fallback};
            return true;
        }
    }
    return false;
}

}  // namespace

bool bind_dynamic_field(const Module& module, uint32_t token, Call& result) {
    const auto& t = module.tables;
    const auto rid = token & 0xffffffu;
    if ((token >> 24) != 10 || !rid || rid > t.count(10)) return false;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) == 4 && t.string(t.get(10, rid, 1)) == "Target") {
        const auto site = dynamic_site_spec(module, 0x1b000000u | (parent >> 3));
        if (!dynamic_site(site) || !Shape(module, t.blob(t.get(10, rid, 2))).end({6, 0x13, 0})) return false;
        result = {{{Kind::DynamicHandle, site.token + 6}, {}, true}, site, token, Builtin::DynamicField, SiteTarget};
        return true;
    }
    if ((parent & 7u) == 1 && t.string(t.get(10, rid, 1)) == "EmptyMetaObjects" &&
        named(module, 0x01000000u | (parent >> 3), "DynamicMetaObject")) {
        Shape sig(module, t.blob(t.get(10, rid, 2)));
        if (!sig.take({6, 0x1d, 0x12}) || !exact(module, sig, "DynamicMetaObject") || !sig.end()) return false;
        result = {{metas, {}, false}, meta, token, Builtin::DynamicField, EmptyMetas};
        return true;
    }
    if ((parent & 7u) != 1 || t.string(t.get(10, rid, 1)) != "Empty" ||
        !named(module, 0x01000000u | (parent >> 3), "BindingRestrictions")) return false;
    Shape sig(module, t.blob(t.get(10, rid, 2)));
    if (!sig.take({6, 0x12}) || !exact(module, sig, "BindingRestrictions") || !sig.end()) return false;
    result = {{restriction, {}, false}, restriction, token, Builtin::DynamicField, Empty};
    return true;
}

bool bind_dynamic(const BindingRequest& r, Call& result) {
    if (r.instantiated && r.name == "Lambda" && (r.parent & 7u) == 1)
        return bind_tree(r, dynamic_type(r.module, 0x01000000u | (r.parent >> 3)), result);
    if (r.instantiated && (r.name == "BindDelegate" || r.name == "CacheTarget") && r.method_arity == 1 &&
        r.method_argument_tag == 0x15 && (r.method_argument_token >> 24) == 43 && (r.parent & 7u) == 1 &&
        dynamic_type(r.module, 0x01000000u | (r.parent >> 3)) == site_binder) {
        const auto& tables = r.module.tables;
        const auto row = r.method_argument_token & 0xffffffu;
        if (!row || row > tables.count(43) || tables.get(43, row, 0) != ((r.token & 0xffffffu) << 1 | 1u))
            return false;
        Shape spec(r.module, tables.blob(tables.get(43, row, 1)));
        if (!spec.take({0x0a, 1})) return false;
        const auto target = dynamic_site_shape(r.module, spec);
        auto sig = r.shape;
        if (r.name == "CacheTarget") {
            if (target != Type{Kind::DynamicHandle, int_site.token + 6} || !spec.end() ||
                !sig.end({0x30, 1, 1, 1, 0x1e, 0})) return false;
            result = {{{}, {target}, true}, site_binder, r.token, Builtin::Dynamic, DynamicObjects::cache_target};
            return true;
        }
        uint32_t token;
        if (!dynamic_target(target) || !spec.end() || !sig.take({0x30, 1, 2, 0x1e, 0, 0x15, 0x12}) ||
            !sig.type_ref(token) || !named(r.module, token, "CallSite`1", "System.Runtime.CompilerServices") ||
            !sig.end({1, 0x1e, 0, 0x1d, 0x1c})) return false;
        result = {{target, {{Kind::DynamicHandle, target.token - 6}, {Kind::ObjectArray}}, true},
                  site_binder, r.token, Builtin::Dynamic, BindDelegate};
        return true;
    }
    // The compiler emits this MethodSpec for omitted params string[] in
    // CallInfo. Keep its identity shared across calls in this execution.
    if (r.instantiated && r.method_arity == 1 && r.method_argument_tag == 0x0e &&
        r.name == "Empty" && r.runtime_owner("Array") && r.shape.end({0x10, 1, 0, 0x1d, 0x1e, 0})) {
        result = {{{Kind::StringArray}, {}, false}, {}, r.token, Builtin::Dynamic, EmptyStrings};
        return true;
    }
    if (r.instantiated && r.method_arity == 1 && r.method_argument_tag == 0x0e &&
        r.name == "Count" && (r.parent & 7u) == 1) {
        auto s = r.shape;
        const auto& t = r.module.tables;
        const auto rid = r.parent >> 3;
        const auto scope = t.get(1, rid, 0);
        if (t.string(t.get(1, rid, 1)) != "Enumerable" || t.string(t.get(1, rid, 2)) != "System.Linq" ||
            (scope & 3) != 2 || !(scope >> 2) || (scope >> 2) > t.count(35) ||
            metadata::read_assembly_ref(r.module.pe, t, scope >> 2) !=
            "System.Linq, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0" ||
            !s.take({0x10, 1, 1, 8, 0x15, 0x12}) || !s.runtime("IEnumerable`1", "System.Collections.Generic") ||
            !s.end({1, 0x1e, 0})) return false;
        result = {{{Kind::I32}, {member_names}, false}, {}, r.token, Builtin::Dynamic, MemberCount};
        return true;
    }
    if (r.instantiated || r.method_arity) return false;
    const auto& m = r.module;
    const auto name = r.name;
    auto s = r.shape;
    constexpr Type object{Kind::Object}, integer{Kind::I32}, type{Kind::RuntimeType};
    if (name == "DynamicInvoke" && r.runtime_owner("Delegate") && s.end({0x20, 1, 0x1c, 0x1d, 0x1c})) {
        result = {{object, {{Kind::ObjectArray}}, true}, {Kind::Delegate}, r.token, Builtin::DynamicInvoke};
        return true;
    }
    const auto bind = [&](uint32_t id, Type owner, Type out, std::initializer_list<Type> args = {}) {
        const bool ctor = id == Meta || id == CallInfo || id == Expando || id == ParameterView;
        result = {{out, args, owner.kind != Kind::Void}, owner, r.token,
                  ctor ? Builtin::DynamicCtor : Builtin::Dynamic, id};
        return true;
    };
    if (name == "Compile" && (r.parent & 7u) == 1 &&
        dynamic_type(m, 0x01000000u | (r.parent >> 3)) == lambda_expr) {
        const bool parameter = s.take({0x20, 1});
        if ((!parameter && !s.take({0x20, 0})) || !s.take({0x12}) || !s.runtime("Delegate")) return false;
        constexpr Type delegate_type{Kind::Delegate};
        if (!parameter && s.end()) return bind(DynamicObjects::compile_inferred, lambda_expr, delegate_type);
        if (parameter && s.end({2})) return bind(DynamicObjects::compile_inferred, lambda_expr, delegate_type, {integer});
        uint32_t token;
        return parameter && s.take({0x12}) && s.type_ref(token) && dynamic_type(m, token) == debug_generator &&
            s.end() && bind(DynamicObjects::compile_inferred, lambda_expr, delegate_type, {debug_generator});
    }
    if ((r.parent & 7u) == 4 && (name == "Compile" || name == "Update")) {
        const auto row = r.parent >> 3;
        if (!row || row > m.tables.count(27)) return false;
        Shape owner(m, m.tables.blob(m.tables.get(27, row, 0)));
        if (!owner.take({0x15, 0x12}) || !exact(m, owner, "Expression`1", true) || !owner.take({1})) return false;
        const auto count = dynamic_lambda_func(m, owner);
        if (!count || !owner.end()) return false;
        if (name == "Update") {
            return s.take({0x20, 2, 0x15, 0x12}) && exact(m, s, "Expression`1", true) &&
                s.take({1, 0x13, 0, 0x12}) && exact(m, s, "Expression", true) &&
                s.take({0x15, 0x12}) && s.runtime("IEnumerable`1", "System.Collections.Generic") &&
                s.take({1, 0x12}) && exact(m, s, "ParameterExpression", true) && s.end() &&
                bind(TreeUpdateLambda0 + count - 1, lambda_expr, lambda_expr, {expression, parameter_sequence});
        }
        const auto func = dynamic_func_type(m, count - 1);
        if (!func.token) return false;
        const auto id = count <= 3 ? DynamicObjects::compile_lambda + count - 1 :
            DynamicObjects::compile_predicate + count - 3;
        if (s.end({0x20, 0, 0x13, 0})) return bind(id, lambda_expr, func);
        if (s.end({0x20, 1, 0x13, 0, 2})) return bind(id, lambda_expr, func, {integer});
        uint32_t token;
        return s.take({0x20, 1, 0x13, 0, 0x12}) && s.type_ref(token) &&
            dynamic_type(m, token) == debug_generator && s.end() && bind(id, lambda_expr, func, {debug_generator});
    }
    if ((r.parent & 7u) == 4 && (name == "Invoke" || name == "Create" || name == "get_Update")) {
        const auto kind = dynamic_site_spec(m, 0x1b000000u | (r.parent >> 3));
        uint32_t token;
        if (dynamic_site(kind)) {
            if (name == "Create" && s.take({0, 1, 0x15, 0x12}) && s.type_ref(token) &&
                named(m, token, "CallSite`1", "System.Runtime.CompilerServices") &&
                s.take({1, 0x13, 0, 0x12}) && s.type_ref(token) && dynamic_type(m, token) == site_binder && s.end()) {
                result = {{kind, {site_binder}, false}, {}, r.token, Builtin::Dynamic, DynamicObjects::create_site};
                return true;
            }
            if (name == "get_Update" && s.end({0x20, 0, 0x13, 0}))
                return bind(SiteUpdate, kind, {Kind::DynamicHandle, kind.token + 6});
        }
        if (dynamic_target(kind) && name == "Invoke") {
            const Type site{Kind::DynamicHandle, kind.token - 6};
            const bool single = site == int_site || site == object_site || site == bool_site || site == char_site;
            if (single ? !s.end({0x20, 2, 0x13, 2, 0x13, 0, 0x13, 1}) :
                         !s.end({0x20, 3, 0x13, 3, 0x13, 0, 0x13, 1, 0x13, 2})) return false;
            std::vector<Type> args{call_site, object};
            if (!single) args.push_back(site == indexed_site ? integer : object);
            const Type out = site == int_site || site == bool_site || site == comparison_site ||
                             site == char_site ? integer : object;
            result = {{out, std::move(args), true}, kind, r.token, Builtin::Dynamic, DynamicObjects::invoke_target};
            return true;
        }
        return false;
    }
    if ((r.parent & 7u) == 4 && name == ".ctor") {
        const auto row = r.parent >> 3;
        if (!row || row > m.tables.count(27)) return false;
        Shape spec(m, m.tables.blob(m.tables.get(27, row, 0)));
        if (parameter_collection(m, spec) && spec.end() && s.take({0x20, 1, 1, 0x15, 0x12}) &&
            s.runtime("IList`1", "System.Collections.Generic") && s.end({1, 0x13, 0}))
            return bind(ParameterView, parameter_view, {}, {dynamic_detail::parameters});
        return false;
    }
    if ((r.parent & 7u) == 4 && (name == "get_Count" || name == "get_Item")) {
        const auto row = r.parent >> 3;
        if (row && row <= m.tables.count(27)) {
            Shape spec(m, m.tables.blob(m.tables.get(27, row, 0)));
            auto elements = spec;
            auto cases = spec;
            auto handlers = spec;
            if (dynamic_handler_view(m, handlers) && handlers.end()) {
                if (name == "get_Count" && s.end({0x20, 0, 8})) return bind(TreeCount, handler_view, integer);
                if (name == "get_Item" && s.end({0x20, 1, 0x13, 0, 8}))
                    return bind(TreeItem, handler_view, handler, {integer});
                return false;
            }
            if (dynamic_case_view(m, cases) && cases.end()) {
                if (name == "get_Count" && s.end({0x20, 0, 8})) return bind(TreeCount, case_view, integer);
                if (name == "get_Item" && s.end({0x20, 1, 0x13, 0, 8})) return bind(TreeItem, case_view, switch_case, {integer});
                return false;
            }
            if (dynamic_expression_view(m, elements) && elements.end()) {
                if (name == "get_Count" && s.end({0x20, 0, 8})) return bind(TreeCount, expression_view, integer);
                if (name == "get_Item" && s.end({0x20, 1, 0x13, 0, 8}))
                    return bind(TreeItem, expression_view, expression, {integer});
                return false;
            }
            if (parameter_collection(m, spec) && spec.end()) {
                if (name == "get_Count" && s.end({0x20, 0, 8})) return bind(TreeCount, parameter_view, integer);
                if (name == "get_Item" && s.end({0x20, 1, 0x13, 0, 8}))
                    return bind(TreeItem, parameter_view, parameter_expr, {integer});
                return false;
            }
        }
        if (!row || row > m.tables.count(27) ||
            !collection(Shape(m, m.tables.blob(m.tables.get(27, row, 0))))) return false;
        if (name == "get_Count" && s.end({0x20, 0, 8})) return bind(NameCount, names, integer);
        if (name == "get_Item" && s.end({0x20, 1, 0x13, 0, 8})) return bind(Name, names, {Kind::String}, {integer});
    }
    if ((r.parent & 7u) != 1) return false;
    const auto parent = 0x01000000u | (r.parent >> 3);
    if (binder_factory(r, result)) return true;
    if (named(m, parent, "DynamicObject")) return bind_default(r, parent, result);
    const auto owner = dynamic_type(m, parent);
    if (name == "IsInternalFrame" && named(m, parent, "CallSiteHelpers", "System.Runtime.CompilerServices") &&
        s.take({0, 1, 2, 0x12}) && s.runtime("MethodBase", "System.Reflection") && s.end()) {
        result = {{integer, {{Kind::MethodInfo}}, false}, {}, r.token, Builtin::Dynamic, DynamicObjects::is_internal_frame};
        return true;
    }
    if (owner == call_site) {
        uint32_t token;
        if (name == "Create" && s.take({0, 2, 0x12}) && s.type_ref(token) &&
            dynamic_type(m, token) == call_site && s.take({0x12}) && s.runtime("Type") &&
            s.take({0x12}) && s.type_ref(token) && dynamic_type(m, token) == site_binder && s.end()) {
            result = {{call_site, {type, site_binder}, false}, {}, r.token,
                      Builtin::Dynamic, DynamicObjects::create_untyped};
            return true;
        }
        if (name == "get_Binder" && s.take({0x20, 0, 0x12}) &&
            s.type_ref(token) && dynamic_type(m, token) == site_binder && s.end())
            return bind(SiteBinder, call_site, site_binder);
        return false;
    }
    if (owner == site_binder && name == "get_UpdateLabel" && s.take({0, 0, 0x12}) &&
        exact(m, s, "LabelTarget", true) && s.end())
        return bind(UpdateLabel, {}, label_target);
    if (owner == label_target) {
        if (name == "get_Name" && s.end({0x20, 0, 0x0e})) return bind(LabelName, owner, {Kind::String});
        if (name == "get_Type" && s.take({0x20, 0, 0x12}) && s.runtime("Type") && s.end())
            return bind(LabelType, owner, type);
    }
    if (owner.kind != Kind::DynamicHandle) return false;
    if (bind_operation(r, owner, result)) return true;
    if (bind_tree(r, owner, result)) return true;
    if (bind_control(r, owner, result)) return true;
    if (owner == expression && (name == "Parameter" || name == "Label")) {
        if (!s.take({0, 1, 0x12}) || !exact(m, s, name == "Parameter" ? "ParameterExpression" : "LabelTarget", true) ||
            !s.take({0x12}) || !s.runtime("Type") || !s.end()) return false;
        return name == "Parameter" ? bind(Parameter, {}, parameter_expr, {type}) : bind(Label, {}, label_target, {type});
    }
    if (owner == conditional_expr || owner == type_binary_expr || (owner == goto_expression && name != "get_Kind")) {
        if (!s.take({0x20, 0, 0x12})) return false;
        if (owner == type_binary_expr && name == "get_TypeOperand" && s.runtime("Type") && s.end())
            return bind(TypeOperand, owner, type);
        if (owner == goto_expression && name == "get_Target" && exact(m, s, "LabelTarget", true) && s.end())
            return bind(GotoTarget, owner, label_target);
        if (!exact(m, s, "Expression", true) || !s.end()) return false;
        if (owner == type_binary_expr && name == "get_Expression") return bind(MemberSource, owner, expression);
        if (owner == goto_expression && name == "get_Value") return bind(GotoValue, owner, expression);
        if (owner == conditional_expr) {
            if (name == "get_Test") return bind(Test, owner, expression);
            if (name == "get_IfTrue") return bind(IfTrue, owner, expression);
            if (name == "get_IfFalse") return bind(IfFalse, owner, expression);
        }
        return false;
    }
    if (owner == expando && name == ".ctor" && s.end({0x20, 0, 1})) return bind(Expando, owner, {});
    if (owner == provider && name == "GetMetaObject" && s.take({0x20, 1, 0x12}) &&
        exact(m, s, "DynamicMetaObject") && s.take({0x12}) && exact(m, s, "Expression", true) && s.end())
        return bind(ProviderMeta, owner, meta, {expression});
    if (owner == meta && name == "GetDynamicMemberNames" && s.take({0x20, 0, 0x15, 0x12}) &&
        s.runtime("IEnumerable`1", "System.Collections.Generic") && s.end({1, 0x0e}))
        return bind(MemberNames, owner, member_names);
    if (owner == restriction && name == "Combine" && s.take({0, 1, 0x12}) &&
        exact(m, s, "BindingRestrictions") && s.take({0x15, 0x12}) &&
        s.runtime("IList`1", "System.Collections.Generic") && s.take({1, 0x12}) &&
        exact(m, s, "DynamicMetaObject") && s.end()) return bind(Combine, {}, restriction, {metas});
    if (owner == unary_expression || owner == binary_expression || owner == member_expression ||
        owner == index_expression || owner == call_expression) {
        if (!s.take({0x20, 0, 0x12}) || !exact(m, s, "Expression", true) || !s.end()) return false;
        if (owner == unary_expression && name == "get_Operand") return bind(Operand, owner, expression);
        if (owner == binary_expression && name == "get_Left") return bind(Left, owner, expression);
        if (owner == binary_expression && name == "get_Right") return bind(Right, owner, expression);
        if ((owner == member_expression && name == "get_Expression") ||
            ((owner == index_expression || owner == call_expression) && name == "get_Object"))
            return bind(MemberSource, owner, expression);
        return false;
    }
    if (owner == invoke_on_get && name == "get_InvokeOnGet" && s.end({0x20, 0, 2}))
        return bind(InvokeOnGet, owner, integer);
    if (owner == goto_expression && name == "get_Kind" && s.take({0x20, 0, 0x11}) &&
        exact(m, s, "GotoExpressionKind", true) && s.end()) return bind(GotoKind, owner, integer);
    if (dynamic_assignable(meta_binder, owner)) {
        if (owner == meta_binder && name == "GetUpdateExpression" && s.take({0x20, 1, 0x12}) &&
            exact(m, s, "Expression", true) && s.take({0x12}) && s.runtime("Type") && s.end())
            return bind(UpdateExpression, owner, expression, {type});
        if (owner == meta_binder && name == "Defer") {
            auto single = s;
            if (single.take({0x20, 1, 0x12}) && exact(m, single, "DynamicMetaObject") &&
                single.take({0x1d, 0x12}) && exact(m, single, "DynamicMetaObject") && single.end())
                return bind(Defer, owner, meta, {metas});
            if (s.take({0x20, 2, 0x12}) && exact(m, s, "DynamicMetaObject") &&
                s.take({0x12}) && exact(m, s, "DynamicMetaObject") &&
                s.take({0x1d, 0x12}) && exact(m, s, "DynamicMetaObject") && s.end())
                return bind(Defer, owner, meta, {meta, metas});
            return false;
        }
        if (name == "get_ReturnType" && s.take({0x20, 0, 0x12}) && s.runtime("Type") && s.end())
            return bind(ReturnType, owner, type);
        if ((owner == binary_binder || owner == unary_binder) && name == "get_Operation" && s.take({0x20, 0, 0x11}) &&
            exact(m, s, "ExpressionType", true) && s.end()) return bind(BinderOperation, owner, integer);
        if (owner == convert_binder && name == "get_Type" && s.take({0x20, 0, 0x12}) && s.runtime("Type") && s.end())
            return bind(BinderType, owner, type);
        if (owner == convert_binder && name == "get_Explicit" && s.end({0x20, 0, 2})) return bind(Explicit, owner, integer);
        if (owner == get_member || owner == set_member || owner == invoke_member || owner == delete_member) {
            if (name == "get_Name" && s.end({0x20, 0, 0x0e})) return bind(BinderName, owner, {Kind::String});
            if (name == "get_IgnoreCase" && s.end({0x20, 0, 2})) return bind(IgnoreCase, owner, integer);
        }
        if ((owner == get_index || owner == set_index || owner == delete_index || owner == create_instance ||
             owner == dynamic_detail::invoke_binder ||
             owner == invoke_member) && name == "get_CallInfo" && s.take({0x20, 0, 0x12}) &&
            exact(m, s, "CallInfo") && s.end()) return bind(BinderCallInfo, owner, call_info);
        return false;
    }
    if (named(m, parent, "Expression", expressions)) {
        if (name == "Constant" && s.take({0, 1, 0x12}) && exact(m, s, "ConstantExpression", true) &&
            s.end({0x1c})) return bind(Constant, {}, constant_expression, {object});
        if (name == "get_Type" && s.take({0x20, 0, 0x12}) && s.runtime("Type") && s.end())
            return bind(ExpressionType, expression, type);
        if (name == "get_NodeType" && s.take({0x20, 0, 0x11}) && exact(m, s, "ExpressionType", true) && s.end())
            return bind(NodeType, expression, integer);
    } else if (named(m, parent, "ConstantExpression", expressions)) {
        if (name == "get_Value" && s.end({0x20, 0, 0x1c})) return bind(Value, constant_expression, object);
    } else if (named(m, parent, "BindingRestrictions")) {
        if (name == "ToExpression" && s.take({0x20, 0, 0x12}) && exact(m, s, "Expression", true) && s.end())
            return bind(ToExpression, restriction, expression);
        if (name == "Merge" && s.take({0x20, 1, 0x12}) && exact(m, s, "BindingRestrictions") &&
            s.take({0x12}) && exact(m, s, "BindingRestrictions") && s.end())
            return bind(Merge, restriction, restriction, {restriction});
        const uint8_t count = name == "GetExpressionRestriction" ? 1 : 2;
        if (!s.take({0, count, 0x12}) || !exact(m, s, "BindingRestrictions") ||
            !s.take({0x12}) || !exact(m, s, "Expression", true)) return false;
        if (name == "GetExpressionRestriction" && s.end())
            return bind(ExpressionRule, {}, restriction, {expression});
        if (name == "GetInstanceRestriction" && s.end({0x1c}))
            return bind(InstanceRule, {}, restriction, {expression, object});
        if (name == "GetTypeRestriction" && s.take({0x12}) && s.runtime("Type") && s.end())
            return bind(TypeRule, {}, restriction, {expression, type});
    } else if (named(m, parent, "DynamicMetaObject")) {
        if (name == ".ctor") {
            auto three = s;
            const bool supplied = three.take({0x20, 3, 1, 0x12});
            if (!supplied && !s.take({0x20, 2, 1, 0x12})) return false;
            auto& ctor = supplied ? three : s;
            if (!exact(m, ctor, "Expression", true) || !ctor.take({0x12}) || !exact(m, ctor, "BindingRestrictions"))
                return false;
            if (supplied && ctor.end({0x1c})) return bind(Meta, meta, {}, {expression, restriction, object});
            if (!supplied && s.end()) return bind(Meta, meta, {}, {expression, restriction});
        }
        if (name == "Create" && s.take({0, 2, 0x12}) && exact(m, s, "DynamicMetaObject") &&
            s.take({0x1c, 0x12}) && exact(m, s, "Expression", true) && s.end())
            return bind(Create, {}, meta, {object, expression});
        if (name == "get_HasValue" && s.end({0x20, 0, 2})) return bind(HasValue, meta, integer);
        if (name == "get_Value" && s.end({0x20, 0, 0x1c})) return bind(Value, meta, object);
        if (!s.take({0x20, 0, 0x12})) return false;
        if (name == "get_Expression" && exact(m, s, "Expression", true) && s.end())
            return bind(Expression, meta, expression);
        if (name == "get_Restrictions" && exact(m, s, "BindingRestrictions") && s.end())
            return bind(Restrictions, meta, restriction);
        if ((name == "get_RuntimeType" || name == "get_LimitType") && s.runtime("Type") && s.end())
            return bind(name == "get_RuntimeType" ? RuntimeType : LimitType, meta, type);
    } else if (named(m, parent, "CallInfo")) {
        if (name == "Equals" && s.end({0x20, 1, 2, 0x1c}))
            return bind(CallInfoEquals, call_info, integer, {call_info});
        if (name == "GetHashCode" && s.end({0x20, 0, 8}))
            return bind(CallInfoHash, call_info, integer);
        if (name == ".ctor" && s.take({0x20, 2, 1, 8}) &&
            (s.end({0x1d, 0x0e}) || (s.take({0x15, 0x12}) &&
             s.runtime("IEnumerable`1", "System.Collections.Generic") && s.end({1, 0x0e}))))
            return bind(CallInfo, call_info, {}, {integer, {Kind::StringArray}});
        if (name == "get_ArgumentCount" && s.end({0x20, 0, 8})) return bind(Count, call_info, integer);
        if (name == "get_ArgumentNames" && s.take({0x20, 0}) && collection(s))
            return bind(Names, call_info, names);
    }
    return false;
}

uint32_t DynamicObjects::add(Node item) {
    if (nodes_.size() >= 65536) throw StorageError{7, "dynamic node limit"};
    if (item.identity.kind == Kind::Void) {
        switch (item.form) {
        case Form::Expression: item.identity = item.operation == 9 ? constant_expression : expression; break;
        case Form::Meta: item.identity = meta; break;
        case Form::CallInfo: item.identity = call_info; break;
        case Form::Names: item.identity = names; break;
        case Form::MemberNames: item.identity = member_names; break;
        case Form::Expando: item.identity = expando; break;
        case Form::Argument: item.identity = argument; break;
        case Form::Binder: case Form::Array: case Form::Site: case Form::Target:
            throw StorageError{3, "missing dynamic identity"};
        default: item.identity = restriction; break;
        }
    }
    nodes_.push_back(std::move(item));
    return static_cast<uint32_t>(nodes_.size());
}

void DynamicObjects::charge(size_t cost) {
    if (cost > remaining_) throw StorageError{7, "dynamic binding budget"};
    remaining_ -= cost;
}

bool DynamicObjects::instance(uint32_t id, Type target) const {
    return id && dynamic_assignable(target, node(id).identity);
}

uint32_t DynamicObjects::new_array(Type element, int32_t count) {
    if (count < 0) invalid("System.OverflowException");
    Node array{Form::Array};
    array.identity = dynamic_array(element);
    if (!dynamic_handle(array.identity)) throw StorageError{5, "unsupported dynamic element"};
    charge(static_cast<size_t>(count));
    array.names.resize(static_cast<size_t>(count));
    return add(std::move(array));
}

int32_t DynamicObjects::length(uint32_t id) const {
    if (!id) invalid("System.NullReferenceException");
    const auto& array = node(id);
    if (array.form != Form::Array) throw StorageError{3, "expected dynamic array"};
    return static_cast<int32_t>(array.names.size());
}

uint32_t DynamicObjects::get(uint32_t id, int32_t index) const {
    const auto count = length(id);
    if (index < 0 || index >= count) invalid("System.IndexOutOfRangeException");
    return node(id).names[static_cast<size_t>(index)];
}

void DynamicObjects::set(uint32_t id, int32_t index, uint32_t value) {
    const auto count = length(id);
    if (index < 0 || index >= count) invalid("System.IndexOutOfRangeException");
    if (value && !instance(value, dynamic_element(node(id).identity))) invalid("System.ArrayTypeMismatchException");
    nodes_[id - 1].names[static_cast<size_t>(index)] = value;
}

uint32_t DynamicObjects::create_binder(Type identity, const std::vector<DynamicValue>& args, StringPool& strings) {
    Node item{Form::Binder};
    item.identity = identity;
    for (const auto& factory : factories) {
        if (factory.type == identity) item.flags = args.at(0).bits & factory.flags;
    }
    item.type = static_cast<uint32_t>(Kind::Object);
    const bool has_args = identity != convert_binder && identity != is_event;
    item.context = args.at(args.size() - (has_args ? 2 : 1)).bits;
    if (identity == binary_binder || identity == unary_binder) {
        const uint32_t op = args.at(1).bits;
        // Accepted System.Linq.Expressions.ExpressionType values, including
        // assignment operators. The binding path below has a smaller domain.
        check_operation(identity, op);
        item.operation = op;
        if (op == 83 || op == 84) item.type = static_cast<uint32_t>(Kind::Boolean);
    } else if (identity == convert_binder) {
        item.type = args.at(1).bits;
        require(item.type);
    } else if (identity == get_member || identity == set_member || identity == invoke_member || identity == is_event) {
        item.name = args.at(1).bits;
        if (identity == is_event) item.type = static_cast<uint32_t>(Kind::Boolean);
    }
    if (has_args && args.back().bits) {
        const auto& array = node(args.back().bits);
        if (array.identity != arguments) throw StorageError{3, "expected argument info array"};
        charge(array.names.size());
        item.names = array.names;
        for (const auto arg : item.names) if (!arg) invalid("System.NullReferenceException");
    }
    if (identity == get_index || identity == set_index || identity == invoke_binder || identity == invoke_member) {
        const size_t excluded = identity == set_index ? 2 : 1;
        if (item.names.size() < excluded) invalid("System.ArgumentException");
        const auto count = static_cast<uint32_t>(item.names.size() - excluded);
        Node list{Form::Names};
        for (uint32_t i = 1; i <= count; ++i) {
            const auto& arg = node(item.names[i]);
            if (arg.flags & 4) {
                require(arg.name);
                list.names.push_back(arg.name);
            }
        }
        item.left = add({Form::CallInfo, add(std::move(list)), 0, count});
    }
    if (identity == get_member || identity == set_member || identity == invoke_member) require(item.name);
    // C# canonicalizes equivalent binders, including argument names by value.
    for (const auto id : binders_) {
        charge(1);
        const auto& prior = node(id);
        if (prior.identity != identity || prior.flags != item.flags || prior.context != item.context ||
            prior.type != item.type || prior.operation != item.operation ||
            prior.names.size() != item.names.size() || !strings.equal(prior.name, item.name)) continue;
        charge(item.names.size());
        bool same = true;
        for (size_t i = 0; i < item.names.size(); ++i) {
            const auto& a = node(item.names[i]);
            const auto& b = node(prior.names[i]);
            if (a.flags != b.flags || !strings.equal(a.name, b.name)) { same = false; break; }
        }
        if (same) return id;
    }
    const auto id = add(std::move(item));
    binders_.push_back(id);
    return id;
}

void DynamicObjects::attach_binder(uint32_t id, uint32_t object) {
    if (node(id).identity != site_binder) throw StorageError{3, "invalid custom binder"};
    nodes_[id - 1].value = {object, Kind::Object};
}

void DynamicObjects::cache_rule(uint32_t binder, uint32_t rule) {
    require(rule);
    if (node(binder).identity != site_binder ||
        node(rule).identity != Type{Kind::DynamicHandle, int_site.token + 6} || !node(rule).left)
        throw StorageError{5, "unsupported cached call site rule"};
    auto& cache = nodes_[binder - 1].names;
    // The admitted rules all have the same guard (one boxed Int32).
    // A matching earlier rule wins when additional rules are registered.
    if (cache.empty()) cache.push_back(rule);
}

uint32_t DynamicObjects::custom_receiver(uint32_t site, uint32_t& rule) {
    if (!site) invalid("System.NullReferenceException");
    const auto& s = node(site);
    const auto& binder = node(s.left);
    if (binder.identity != site_binder || node(rule).left) return 0;
    if (s.identity != int_site || node(rule).identity != Type{Kind::DynamicHandle, int_site.token + 6})
        throw StorageError{5, "unsupported custom call site delegate"};
    if (binder.names.empty()) return binder.value.bits;
    rule = binder.names.front();
    set_target(site, rule);
    return 0;
}

std::pair<uint32_t, uint32_t> DynamicObjects::custom_parameters(StringPool& strings) {
    const DynamicValue type{static_cast<uint32_t>(Kind::Object), Kind::RuntimeType};
    const auto params = new_array(parameter_expr, 1);
    set(params, 0, invoke(Parameter, 0, {type}, strings).bits);
    const auto view = invoke(ParameterView, 0, {{params, Kind::DynamicHandle}}, strings);
    const auto label = invoke(Label, 0, {{static_cast<uint32_t>(Kind::I32), Kind::RuntimeType}}, strings);
    return {view.bits, label.bits};
}

DynamicValue DynamicObjects::return_value(uint32_t body, uint32_t label) const {
    const auto& result = node(body);
    if (result.identity != goto_expression || result.flags != 1 || result.right != label ||
        node(result.left).identity != constant_expression ||
        node(result.left).type != static_cast<uint32_t>(Kind::I32))
        throw StorageError{5, "custom rule must return a constant Int32 to its label"};
    return node(result.left).value;
}

uint32_t DynamicObjects::bind_constant(uint32_t site, uint32_t label, uint32_t body, int32_t value) {
    (void)return_value(body, label);
    Node rule{Form::Target, node(site).left};
    rule.identity = {Kind::DynamicHandle, int_site.token + 6};
    rule.flags = static_cast<uint32_t>(Kind::I32);
    rule.context = static_cast<uint32_t>(Kind::Null); // no second operand
    rule.has_value = true;
    rule.value = {static_cast<uint32_t>(value), Kind::I32};
    const auto id = add(std::move(rule));
    cache_rule(node(site).left, id);
    set_target(site, id);
    return id;
}

uint32_t DynamicObjects::make_site(Type type, uint32_t binder) {
    require(binder);
    if (!dynamic_site(type) || node(binder).form != Form::Binder) throw StorageError{5, "unsupported call site"};
    auto& update = updates_[type.token];
    if (!update) {
        Node target_node{Form::Target};
        target_node.identity = {Kind::DynamicHandle, type.token + 6};
        update = add(std::move(target_node));
    }
    Node site{Form::Site, binder, update};
    site.identity = type;
    return add(std::move(site));
}

uint32_t DynamicObjects::target(uint32_t site) const {
    if (node(site).form != Form::Site) throw StorageError{3, "invalid call site"};
    return node(site).right;
}

void DynamicObjects::set_target(uint32_t site, uint32_t target_id) {
    const auto& owner = node(site);
    if (owner.form != Form::Site || (target_id && node(target_id).identity !=
        Type{Kind::DynamicHandle, owner.identity.token + 6})) throw StorageError{3, "incompatible site target"};
    nodes_[site - 1].right = target_id;
}

DynamicValue DynamicObjects::invoke_rule(uint32_t target_id, uint32_t site, DynamicValue left,
                                         DynamicValue right, StringPool& strings) {
    if (!site) invalid("System.NullReferenceException");
    const auto& receiver = node(site);
    const auto& selected = node(target_id);
    const auto shape = receiver.identity;
    if (!dynamic_site(shape) || selected.identity != Type{Kind::DynamicHandle, shape.token + 6})
        throw StorageError{5, "call site delegate mismatch"};
    // An already bound delegate carries its own binder. A failed runtime
    // type guard transfers control to the supplied site's update delegate.
    const bool match = selected.left && selected.flags == static_cast<uint32_t>(left.kind) &&
        selected.context == static_cast<uint32_t>(right.kind);
    if (match && selected.has_value) return selected.value;
    const auto binder = match ? selected.left : receiver.left;
    const auto& rule = node(binder);
    const bool pair = shape == pair_site || shape == indexed_site || shape == comparison_site;
    if (rule.identity != convert_binder) {
        if (rule.names.size() != (pair ? 2u : 1u) || node(rule.names[0]).flags ||
            (pair && (node(rule.names[1]).flags & (shape == indexed_site ? ~3u : ~0u))))
            throw StorageError{5, "unsupported site arguments"};
    }
    const auto a = static_cast<int32_t>(left.bits);
    const auto b = static_cast<int32_t>(right.bits);
    const auto arithmetic = [&](int64_t value) {
        if ((rule.flags & 1) && (value < INT32_MIN || value > INT32_MAX)) invalid("System.OverflowException");
        return DynamicValue{static_cast<uint32_t>(value), Kind::I32};
    };
    const auto evaluate = [&]() -> DynamicValue {
        if (rule.identity == convert_binder && !pair && static_cast<uint32_t>(left.kind) == rule.type)
            return left;
        if (rule.identity == unary_binder && !pair && left.kind == Kind::Boolean) {
            if (rule.operation == 83) return left; // IsTrue
            if (rule.operation == 84 || rule.operation == 34)
                return {left.bits ? 0u : 1u, Kind::Boolean};
        }
        if (rule.identity == unary_binder && !pair && left.kind == Kind::I32) {
            if (rule.operation == 28) return arithmetic(-static_cast<int64_t>(a));
            if (rule.operation == 29) return left;
            if (rule.operation == 82) return {~left.bits, Kind::I32};
        }
        if (rule.identity == binary_binder && pair && !(rule.flags & ~1u)) {
            if (left.kind == Kind::String && right.kind == Kind::String && rule.operation == 0)
                return {strings.concat(left.bits, right.bits), Kind::String};
            if (left.kind != Kind::I32 || right.kind != Kind::I32)
                throw StorageError{5, "unsupported binary site types"};
            switch (rule.operation) {
            case 0: return arithmetic(static_cast<int64_t>(a) + b);
            case 26: return arithmetic(static_cast<int64_t>(a) * b);
            case 42: return arithmetic(static_cast<int64_t>(a) - b);
            case 2: return {left.bits & right.bits, Kind::I32};
            case 14: return {left.bits ^ right.bits, Kind::I32};
            case 36: return {left.bits | right.bits, Kind::I32};
            case 13: return {a == b, Kind::Boolean};
            case 15: return {a > b, Kind::Boolean};
            case 16: return {a >= b, Kind::Boolean};
            case 20: return {a < b, Kind::Boolean};
            case 21: return {a <= b, Kind::Boolean};
            case 35: return {a != b, Kind::Boolean};
            default: break;
            }
        }
        if (left.kind == Kind::String && rule.identity == get_member && strings.text(rule.name) == u"Length")
            return {static_cast<uint32_t>(strings.text(left.bits).size()), Kind::I32};
        if (left.kind == Kind::String && right.kind == Kind::I32 && rule.identity == get_index) {
            const auto& text = strings.text(left.bits);
            if (right.bits >= text.size()) invalid("System.IndexOutOfRangeException");
            return {text[right.bits], Kind::Character};
        }
        throw StorageError{5, "unsupported dynamic site operation"};
    };
    auto result = evaluate();
    if ((shape == int_site && result.kind != Kind::I32) ||
        (shape == char_site && result.kind != Kind::Character) ||
        ((shape == bool_site || shape == comparison_site) && result.kind != Kind::Boolean))
        throw StorageError{5, "unsupported call site return type"};
    if (!match) {
        auto& cached = site_rules_[{binder, shape.token, left.kind, right.kind}];
        if (!cached) {
            Node target_node{Form::Target, binder};
            target_node.identity = selected.identity;
            target_node.flags = static_cast<uint32_t>(left.kind);
            target_node.context = static_cast<uint32_t>(right.kind);
            cached = add(std::move(target_node));
        }
        set_target(site, cached);
    }
    return result;
}

bool DynamicObjects::is_forward(uint32_t op) const { return op == Bind; }

bool DynamicObjects::equal_call_info(uint32_t lhs, uint32_t rhs, StringPool& strings) const {
    const auto& left = node(lhs);
    if (left.form != Form::CallInfo) throw StorageError{5, "unsupported dynamic equality"};
    if (!rhs || node(rhs).form != Form::CallInfo || left.type != node(rhs).type) return false;
    const auto& a = node(left.left).names;
    const auto& b = node(node(rhs).left).names;
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
        [&](uint32_t x, uint32_t y) { return strings.equal(x, y); });
}

uint32_t DynamicObjects::hash_call_info(uint32_t id, StringPool& strings) const {
    const auto& info = node(id);
    if (info.form != Form::CallInfo) throw StorageError{5, "unsupported dynamic hash"};
    uint32_t hash = 6551;
    for (auto name : node(info.left).names)
        hash ^= (hash << 5) ^ ordinal_string_hash(strings.text(name), false);
    return hash ^ info.type;
}

DynamicObjects::Dispatch DynamicObjects::dispatch(uint32_t op, uint32_t binder, uint32_t target,
                                                   const std::vector<DynamicValue>& args) {
    if (op != BinderBind && op != Bind && op != Fallback && op != InvokeFallback) return {};
    const auto kind = node(binder).identity;
    const auto subject = op == Bind ? target : args.at(0).bits;
    if (kind == meta_binder && op == BinderBind) return {"Bind", {subject, args.at(1).bits}};
    if (op == InvokeFallback) return {"FallbackInvoke", {subject, args.at(1).bits, args.at(2).bits}};
    const bool indexed = kind == get_index || kind == set_index || kind == delete_index;
    const bool array = indexed || kind == invoke_binder || kind == invoke_member || kind == create_instance;
    const bool single = kind == binary_binder || kind == set_member;
    std::vector<uint32_t> values{subject};
    if (op == BinderBind) {
        require(subject);
        const auto supplied = args.at(1).bits;
        const int32_t count = supplied ? length(supplied) : 0;
        if (array) {
            require(supplied);
            if (kind == set_index) {
                if (count < 2) invalid("System.ArgumentException");
                const auto indexes = new_array(meta, count - 1);
                for (int32_t i = 0; i < count - 1; ++i) set(indexes, i, get(supplied, i));
                values.push_back(indexes);
                values.push_back(get(supplied, count - 1));
            } else {
                if (indexed && !count) invalid("System.ArgumentException");
                values.push_back(supplied);
            }
        } else {
            if (count != (single ? 1 : 0)) invalid("System.ArgumentException");
            if (single) values.push_back(get(supplied, 0));
        }
    } else {
        for (size_t i = 1; i < args.size(); ++i) values.push_back(args[i].bits);
    }
    const size_t required = kind == set_index ? 4u : (array || single) ? 3u : 2u;
    if (values.size() + 1 == required) values.push_back(0);
    if (values.size() != required) throw StorageError{3, "invalid dynamic fallback arity"};
    for (const auto& factory : factories) {
        if (factory.type == kind) return {"Fallback" + std::string(factory.name), std::move(values)};
    }
    throw StorageError{5, "unsupported local binder"};
}

DynamicValue DynamicObjects::invoke_default(uint32_t op, DynamicValue receiver, uint32_t expression_id) {
    if (op == DefaultMeta) {
        require(expression_id);
        return {add({Form::Meta, expression_id, empty(), receiver.type, 0, receiver, true}), Kind::DynamicHandle};
    }
    if (op == DefaultNames) return {add({Form::MemberNames}), Kind::DynamicHandle};
    // DynamicObject declines each operation. The caller clears the out slot.
    if (op == DefaultTry) return {0, Kind::I32};
    throw StorageError{3, "invalid DynamicObject operation"};
}

uint32_t DynamicObjects::bind(uint32_t binder, uint32_t target, uint32_t other, StringPool& strings,
                              uint32_t assigned, uint32_t suggestion) {
    require(binder);
    require(target);
    const auto& rule = node(binder);
    const auto& source = node(target);
    const auto& input = node(source.left);
    const bool indexed = rule.identity == get_index || rule.identity == set_index;
    const bool invocation = rule.identity == invoke_member || rule.identity == invoke_binder;
    bool pair = rule.identity == binary_binder || rule.identity == set_member || indexed;
    if (indexed || invocation) {
        require(other);
        const auto count = length(other);
        if ((indexed && count != 1) || count > 1) throw StorageError{5, "unsupported dynamic argument count"};
        pair = count == 1;
        other = pair ? get(other, 0) : 0;
    }
    if (pair) require(other);
    if (rule.identity == set_index) require(assigned);
    const auto integer = static_cast<uint32_t>(Kind::I32);
    const auto boolean = static_cast<uint32_t>(Kind::Boolean);
    const auto text = static_cast<uint32_t>(Kind::String);
    if (rule.identity != convert_binder) {
        if (rule.names.size() != (pair ? 2u : 1u) + (assigned ? 1u : 0u))
            throw StorageError{5, "dynamic binder arity"};
        for (auto arg : rule.names) {
            if (node(arg).flags) throw StorageError{5, "unsupported dynamic argument flags"};
        }
    }
    const auto restrict_value = [&](const Node& value) {
        if (value.form != Form::Meta || !value.has_value || !value.type ||
            node(value.left).type != value.type || value.type != value.value.type)
            throw StorageError{5, "dynamic binding requires a known exact runtime type"};
        return add({Form::TypeTest, value.left, 0, value.type});
    };
    auto limits = restrict_value(source);
    if (pair) limits = add({Form::Merge, limits, restrict_value(node(other))});
    if (assigned) limits = add({Form::Merge, limits, restrict_value(node(assigned))});
    const auto make = [&](Type kind, uint32_t op, uint32_t type, uint32_t left, uint32_t right = 0) {
        Node result{Form::Expression, left, right, type, op};
        result.identity = kind;
        result.value_type = type == integer || type == boolean || type == static_cast<uint32_t>(Kind::Character);
        result.name = rule.name;
        return add(std::move(result));
    };
    uint32_t body;
    if (rule.identity == invoke_member && input.type == text && !rule.flags) {
        const auto& name = strings.text(rule.name);
        const bool int_arg = pair && node(other).type == integer;
        const bool str_arg = pair && node(other).type == text;
        const auto result = (!pair && (name == u"Trim" || name == u"ToString" ||
                                       name == u"ToLowerInvariant" || name == u"ToUpperInvariant")) ||
                            (int_arg && (name == u"Substring" || name == u"Remove")) ? text :
                            str_arg && (name == u"Contains" || name == u"StartsWith" ||
                                        name == u"EndsWith" || name == u"Equals") ? boolean :
                            str_arg && (name == u"IndexOf" || name == u"LastIndexOf") ? integer : 0u;
        if (!result) throw StorageError{5, "unsupported dynamic string method"};
        body = make(call_expression, 6, result, source.left, pair ? node(other).left : 0);
    } else if (rule.identity == binary_binder && input.type == text && node(other).type == text &&
               rule.operation == 0 && !(rule.flags & ~1u)) {
        body = make(binary_expression, 0, text, source.left, node(other).left);
    } else if ((rule.identity == set_member && input.type == text && strings.text(rule.name) == u"Length") ||
               (rule.identity == set_index && input.type == text && node(other).type == integer) ||
               (rule.identity == invoke_binder && (input.type == text || input.type == integer))) {
        // A read-only string member or a non-delegate cannot be assigned or
        // invoked. The DLR error suggestion takes precedence over a throw.
        if (suggestion) return suggestion;
        const auto message = rule.identity == set_member ?
            u"Property or indexer 'string.Length' cannot be assigned to -- it is read only" :
            rule.identity == set_index ?
            u"Property or indexer 'string.this[int]' cannot be assigned to -- it is read only" :
            u"Cannot invoke a non-delegate type";
        Node error{Form::Expression};
        error.operation = 31; // New RuntimeBinderException(message), external type
        error.name = strings.create(message);
        body = make(unary_expression, 60, rule.type, add(std::move(error)));
    } else if (rule.identity == convert_binder &&
        (rule.type == input.type || rule.type == static_cast<uint32_t>(Kind::Object))) {
        // Identity and reference widening preserve the original expression.
        // Only boxing needs an explicit conversion to Object.
        body = source.left;
        if (rule.type != input.type && input.value_type) body = make(unary_expression, 10, rule.type, body);
        return add({Form::Meta, body, limits});
    } else if (rule.identity == binary_binder && input.type == integer && node(other).type == integer) {
        auto op = rule.operation;
        const bool comparison = op == 13 || op == 15 || op == 16 || op == 20 || op == 21 || op == 35;
        if (op == 52 || op == 39 || op == 71 || (rule.flags & ~1u))
            throw StorageError{5, "unsupported integer operation"};
        if (op >= 63 && op <= 73) {
            // Compound assignment computes the corresponding binary expression.
            constexpr uint32_t operators[] = {0, 2, 12, 14, 19, 25, 26, 36, 39, 41, 42};
            op = operators[op - 63];
        }
        if (rule.flags & 1) {
            if (op == 0 || op == 26 || op == 42) ++op; // AddChecked, MultiplyChecked, SubtractChecked
        }
        body = make(binary_expression, op, comparison ? boolean : integer, source.left, node(other).left);
    } else if (rule.identity == unary_binder && input.type == integer &&
               (rule.operation == 28 || rule.operation == 29 || rule.operation == 82)) {
        // UnaryPlus is an identity on Int32. OnesComplement lowers to Not.
        const auto op = rule.operation == 82 ? 34u : (rule.flags & 1) ? 30u : 28u;
        body = rule.operation == 29 ? source.left : make(unary_expression, op, integer, source.left);
    } else if (rule.identity == get_member && input.type == text && strings.text(rule.name) == u"Length") {
        body = make(member_expression, 23, integer, source.left);
    } else if (rule.identity == get_index && input.type == text && node(other).type == integer) {
        body = make(index_expression, 55, static_cast<uint32_t>(Kind::Character), source.left, node(other).left);
    } else {
        throw StorageError{5, "unsupported runtime binder target"};
    }
    // Dynamic operations return Object, so a value-type result needs a
    // Convert node. The resulting metaobject describes code, not a known value.
    if (node(body).value_type && node(body).type != rule.type) body = make(unary_expression, 10, rule.type, body);
    return add({Form::Meta, body, limits});
}

const DynamicObjects::Node& DynamicObjects::node(uint32_t id) const {
    if (!id || id > nodes_.size()) throw StorageError{3, "invalid dynamic node"};
    return nodes_[id - 1];
}

uint32_t DynamicObjects::empty() {
    if (!empty_) {
        Node literal{Form::Expression};
        literal.operation = 9; // ExpressionType.Constant
        literal.type = static_cast<uint32_t>(Kind::Boolean);
        literal.value_type = true;
        literal.value = {1, Kind::Boolean};
        empty_ = add({Form::Custom, add(std::move(literal))});
    }
    return empty_;
}

uint32_t DynamicObjects::to_expression(uint32_t id) {
    // Restriction trees can share a subgraph. Traverse each node once,
    // coalescing equal leaves before building a conjunction.
    std::vector<uint32_t> todo{id};
    std::set<uint32_t> seen;
    std::set<std::tuple<Form, uint32_t, uint32_t, Kind, uint32_t>> leaves;
    uint32_t result = 0;
    const auto boolean = static_cast<uint32_t>(Kind::Boolean);
    while (!todo.empty()) {
        const auto current = todo.back();
        todo.pop_back();
        if (!seen.insert(current).second) continue;
        if (!remaining_) throw StorageError{7, "restriction budget"};
        --remaining_;
        const auto& item = node(current);
        if (item.form == Form::Merge) {
            todo.push_back(item.right);
            todo.push_back(item.left);
            continue;
        }
        if (!leaves.emplace(item.form, item.left, item.type, item.value.kind, item.value.bits).second) continue;
        auto next = item.left;
        if (item.form == Form::TypeTest || item.form == Form::Instance) {
            // TypeEqual, Block (capture a non-null instance), or Equal (null).
            const uint32_t op = item.form == Form::TypeTest ? 81 : item.value.bits ? 47 : 13;
            next = add({Form::Expression, current, 0, boolean, op, {}, false, true});
        }
        result = result ? add({Form::Expression, result, next, boolean, 3, {}, false, true}) : next;
    }
    return result;
}

uint32_t DynamicObjects::bind_site_expression(uint32_t receiver, DynamicValue item, uint32_t view,
                                              uint32_t label, StringPool& strings) {
    require(view);
    require(label);
    const auto& rule = node(receiver);
    if (rule.identity != convert_binder && rule.identity != unary_binder)
        throw StorageError{5, "unsupported call site rule"};
    const auto array = node(view).left;
    if (length(array) != 1) invalid("System.ArgumentOutOfRangeException");
    const auto parameter = get(array, 0);
    require(parameter);
    if (!item.value_type || item.type != static_cast<uint32_t>(Kind::I32) ||
        node(parameter).type != item.type || node(label).type != rule.type)
        throw StorageError{5, "call site requires exact argument and return types"};
    const auto source = add({Form::Meta, parameter, empty(), item.type, 0, item, true});
    const auto& binding = node(bind(receiver, source, 0, strings));
    const auto& limits = node(binding.right);
    if (limits.form != Form::TypeTest) throw StorageError{5, "unsupported dynamic site restrictions"};
    // The rule enters the return label when the runtime type matches.
    // Otherwise execution falls through to the next call-site rule.
    const auto nothing = static_cast<uint32_t>(Kind::VoidType);
    Node test{Form::Expression, limits.left, 0, static_cast<uint32_t>(Kind::Boolean), 81, {}, false, true};
    test.identity = type_binary_expr;
    test.context = limits.type;
    Node jump{Form::Expression, binding.left, label, nothing, 53};
    jump.identity = goto_expression;
    jump.flags = 1; // GotoExpressionKind.Return
    Node branch{Form::Expression, add(std::move(test)), add(std::move(jump)), nothing, 8};
    branch.identity = conditional_expr;
    branch.names.push_back(add({Form::Expression, 0, 0, nothing, 51}));
    return add(std::move(branch));
}

DynamicValue DynamicObjects::control(uint32_t op, uint32_t receiver, const std::vector<DynamicValue>& args) {
    const auto nothing = static_cast<uint32_t>(Kind::VoidType);
    const auto boolean = static_cast<uint32_t>(Kind::Boolean);
    const auto handle = [](uint32_t id) { return DynamicValue{id, Kind::DynamicHandle}; };
    const auto arg = [&](size_t i) {
        require(args.at(i).bits);
        return args[i].bits;
    };
    const auto make = [&](Type kind, uint32_t operation, uint32_t type, uint32_t left = 0, uint32_t right = 0) {
        Node item{Form::Expression, left, right, type, operation};
        item.identity = kind;
        item.value_type = type == static_cast<uint32_t>(Kind::I32) || type == boolean ||
                          type == static_cast<uint32_t>(Kind::Character);
        return item;
    };
    const auto read = [&](uint32_t source) {
        if (!source) return std::vector<uint32_t>{};
        const auto type = node(source).identity;
        if (type == expression_view || type == parameter_view || type == case_view || type == handler_view)
            source = node(source).left;
        charge(static_cast<size_t>(length(source)));
        auto values = node(source).names;
        for (const auto id : values) require(id);
        return values;
    };
    const auto view = [&](Type kind, std::vector<uint32_t> values) {
        Node array{Form::Array};
        array.identity = kind == expression_view ? expression_array : kind == case_view ? case_array :
                         kind == handler_view ? handler_array : parameters;
        array.names = std::move(values);
        Node list{Form::Array, add(std::move(array))};
        list.identity = kind;
        return add(std::move(list));
    };
    switch (op) {
#include "vm/typed/expression_forms.inc"
    case TreeVariable: {
        const auto type = arg(0);
        if (type == nothing) invalid("System.ArgumentException");
        auto item = make(parameter_expr, 38, type);
        if (args.size() == 2) item.name = args.back().bits;
        return handle(add(std::move(item)));
    }
    case TreeAssign: {
        const auto left = arg(0), right = arg(args.size() - 1);
        if (node(left).identity != parameter_expr || node(left).type != node(right).type)
            invalid("System.ArgumentException");
        return handle(add(make(binary_expression, 46, node(left).type, left, right)));
    }
    case TreeIfThen: case TreeIfThenElse: {
        const auto test = arg(0), yes = arg(1);
        if (node(test).type != boolean) invalid("System.ArgumentException");
        auto item = make(conditional_expr, 8, nothing, test, yes);
        item.names.push_back(op == TreeIfThen ? add(make(default_expr, 51, nothing)) : arg(2));
        return handle(add(std::move(item)));
    }
    case TreeBlock: case TreeTypedBlock: case TreeSimpleBlock: case TreeUpdateBlock: {
        std::vector<uint32_t> body, variables;
        if (op == TreeSimpleBlock) {
            for (size_t i = 0; i < args.size(); ++i) body.push_back(arg(i));
        } else {
            body = read(arg(args.size() - 1));
            const size_t start = op == TreeTypedBlock ? 1 : 0;
            if (args.size() == start + 2) variables = read(args[start].bits);
        }
        if (std::set<uint32_t>(variables.begin(), variables.end()).size() != variables.size())
            invalid("System.ArgumentException");
        const auto inferred = body.empty() ? nothing : node(body.back()).type;
        const auto type = op == TreeTypedBlock ? arg(0) : op == TreeUpdateBlock ? node(receiver).type : inferred;
        if (type != nothing && type != inferred) invalid("System.ArgumentException");
        if (op == TreeUpdateBlock && body == read(node(receiver).left) &&
            variables == read(node(receiver).right)) return handle(receiver);
        const auto expressions_id = view(expression_view, std::move(body));
        return handle(add(make(block_expr, 47, type, expressions_id, view(parameter_view, std::move(variables)))));
    }
    case TreeBlockResult: {
        const auto& body = node(node(node(receiver).left).left).names;
        if (body.empty()) invalid("System.ArgumentOutOfRangeException");
        return handle(body.back());
    }
    case TreeRuntimeVariables: case TreeRuntimeUpdate: {
        auto variables = read(arg(0));
        if (op == TreeRuntimeUpdate && variables == read(node(receiver).right)) return handle(receiver);
        return handle(add(make(runtime_variables, 57, 0, 0, view(parameter_view, std::move(variables)))));
    }
    case TreeLabelTarget: {
        auto item = make(label_target, 0, args.size() == 2 ? arg(0) : nothing);
        if (!args.empty()) item.name = args.back().bits;
        return handle(add(std::move(item)));
    }
    case TreeLabel: case TreeLabelUpdate: case TreeGoto: case TreeBreak: case TreeReturnJump:
    case TreeContinue: case TreeMakeGoto: case TreeUpdateJump: {
        const bool label = op == TreeLabel || op == TreeLabelUpdate;
        const bool update = op == TreeUpdateJump || op == TreeLabelUpdate;
        const size_t start = op == TreeMakeGoto ? 1u : 0u;
        const auto target = arg(start);
        const auto target_type = node(target).type;
        const bool explicit_type = args.back().kind == Kind::RuntimeType;
        const auto value = args.size() > start + 1 + (explicit_type ? 1u : 0u) ? args[start + 1].bits : 0;
        if (target_type != nothing && (!value || target_type != node(value).type)) invalid("System.ArgumentException");
        if (update && node(receiver).left == value && node(receiver).right == target) return handle(receiver);
        if (label) return handle(add(make(label_expr, 56, target_type, value, target)));
        const auto type = update ? node(receiver).type : explicit_type ? arg(args.size() - 1) : nothing;
        auto item = make(goto_expression, 53, type, value, target);
        item.flags = update ? node(receiver).flags : op == TreeMakeGoto ? args[0].bits : op - TreeGoto;
        return handle(add(std::move(item)));
    }
    case TreeLoop: case TreeLoopUpdate: {
        const bool update = op == TreeLoopUpdate;
        const auto body = arg(update ? 2 : 0);
        const auto stop = update ? args[0].bits : args.size() > 1 ? args[1].bits : 0;
        const auto next = update ? args[1].bits : args.size() > 2 ? args[2].bits : 0;
        if (next && node(next).type != nothing) invalid("System.ArgumentException");
        if (update && node(receiver).left == body && node(receiver).right == stop &&
            node(receiver).names.at(0) == next) return handle(receiver);
        auto item = make(loop_expr, 58, stop ? node(stop).type : nothing, body, stop);
        item.names.push_back(next);
        return handle(add(std::move(item)));
    }
    case TreeContinueLabel: return handle(node(receiver).names.at(0));
    case TreeInvoke: case TreeInvokeUpdate: {
        const auto lambda = arg(0);
        if (node(lambda).identity != lambda_expr) {
            if (node(lambda).type == static_cast<uint32_t>(Kind::I32)) invalid("System.ArgumentException");
            throw StorageError{5, "unsupported invocation target"};
        }
        auto actual = read(args[1].bits);
        const auto& expected = node(node(node(lambda).right).left).names;
        if (expected.size() != actual.size()) invalid("System.InvalidOperationException");
        for (size_t i = 0; i < actual.size(); ++i)
            if (node(actual[i]).type != node(expected[i]).type) invalid("System.ArgumentException");
        if (op == TreeInvokeUpdate && node(receiver).left == lambda && actual == read(node(receiver).right))
            return handle(receiver);
        return handle(add(make(invocation_expr, 17, node(node(lambda).left).type, lambda,
                               view(expression_view, std::move(actual)))));
    }
    case TreeArgCount: return {static_cast<uint32_t>(length(node(node(receiver).right).left)), Kind::I32};
    case TreeGetArg: {
        const auto array = node(node(receiver).right).left;
        if (args[0].bits >= static_cast<uint32_t>(length(array))) invalid("System.ArgumentOutOfRangeException");
        return handle(get(array, static_cast<int32_t>(args[0].bits)));
    }
    case TreeCase: case TreeCaseUpdate: {
        const bool update = op == TreeCaseUpdate;
        const auto body = arg(update ? 1 : 0);
        auto tests = read(args[update ? 0 : 1].bits);
        if (tests.empty()) invalid("System.ArgumentException");
        if (update && body == node(receiver).left && tests == read(node(receiver).right)) return handle(receiver);
        return handle(add(make(switch_case, 0, 0, body, view(expression_view, std::move(tests)))));
    }
    case TreeSwitchDefault: return handle(node(receiver).names.at(0));
    case TreeSwitch: case TreeTypedSwitch: case TreeSwitchUpdate: {
        const bool update = op == TreeSwitchUpdate;
        const size_t start = op == TreeTypedSwitch ? 1u : 0u;
        const auto value = arg(start);
        const auto input = node(value).type;
        if (input == nothing) invalid("System.ArgumentException");
        if (input != boolean && input != static_cast<uint32_t>(Kind::I32))
            throw StorageError{5, "unsupported switch value"};
        if (args.size() == start + 4 && args[start + 2].bits)
            throw StorageError{5, "user-defined switch comparison"};
        const auto fallback = update ? args[2].bits : args.size() > start + 2 ? args[start + 1].bits : 0u;
        auto cases = read(update ? args[1].bits : args.back().bits);
        if (update && node(receiver).left == value && node(receiver).names.at(0) == fallback &&
            cases == read(node(receiver).right)) return handle(receiver);
        const auto declared = update ? node(receiver).type : start ? args[0].bits : 0u;
        const auto inferred = cases.empty() ? (fallback ? node(fallback).type : nothing)
                                           : node(node(cases.front()).left).type;
        const auto type = declared ? declared : inferred;
        const bool discard = declared == nothing;
        uint32_t test_type = 0;
        for (const auto id : cases) {
            const auto& branch = node(id);
            if (!discard && node(branch.left).type != type) invalid("System.ArgumentException");
            const auto& tests = node(node(branch.right).left).names;
            charge(tests.size());
            for (const auto test : tests) {
                if (test_type && node(test).type != test_type) invalid("System.ArgumentException");
                test_type = node(test).type;
            }
        }
        if (test_type && test_type != input) invalid("System.InvalidOperationException");
        if (!discard && (fallback ? node(fallback).type != type : type != nothing))
            invalid("System.ArgumentException");
        auto item = make(switch_expr, 59, type, value, view(case_view, std::move(cases)));
        item.names.push_back(fallback);
        return handle(add(std::move(item)));
    }
    case TreeUpdateType: {
        const auto source = arg(0);
        if (node(receiver).left == source) return handle(receiver);
        auto item = node(receiver);
        item.left = source;
        return handle(add(std::move(item)));
    }
    default: throw StorageError{5, "unsupported control expression"};
    }
}

DynamicValue DynamicObjects::tree(uint32_t op, uint32_t receiver, const std::vector<DynamicValue>& args) {
    if ((op >= TreeBlock && op <= TreeUpdateType) || (op >= TreeCatchType && op <= TreeQuote) ||
        op == explicit_lambda) return control(op, receiver, args);
    if (op >= empty_array) {
        auto& id = empty_arrays_[op];
        if (!id) id = new_array({Kind::DynamicHandle, op - empty_array}, 0);
        return {id, Kind::DynamicHandle};
    }
    const auto handle = [](uint32_t id) { return DynamicValue{id, Kind::DynamicHandle}; };
    const auto integer = static_cast<uint32_t>(Kind::I32);
    const auto boolean = static_cast<uint32_t>(Kind::Boolean);
    const auto object = static_cast<uint32_t>(Kind::Object);
    const auto nothing = static_cast<uint32_t>(Kind::VoidType);
    const auto arg = [&](size_t index) {
        const auto id = args.at(index).bits;
        require(id);
        return id;
    };
    const auto make = [&](Type kind, uint32_t operation, uint32_t type, uint32_t first = 0, uint32_t second = 0) {
        Node item{Form::Expression, first, second, type, operation};
        item.identity = kind;
        item.value_type = type == integer || type == boolean || type == static_cast<uint32_t>(Kind::Character);
        return item;
    };
    switch (op) {
    case TreeDebug: case TreeClearDebug: {
        auto item = make(debug_expression, 48, nothing, arg(0));
        constexpr uint32_t hidden = 0xfeefee;
        item.names = {hidden, 0, hidden, 0};
        if (op == TreeDebug) {
            for (size_t i = 0; i < 4; ++i) item.names[i] = args.at(i + 1).bits;
        }
        const auto& range = item.names;
        item.flags = range[0] == hidden && !range[1] && range[2] == hidden && !range[3];
        if (!item.flags) {
            for (const auto position : range)
                if (interp::signed_bits(position) <= 0) invalid("System.ArgumentOutOfRangeException");
            if (range[0] > range[2] || (range[0] == range[2] && range[1] > range[3]))
                invalid("System.ArgumentException");
        }
        return handle(add(std::move(item)));
    }
    case TreeDocument: return handle(node(receiver).left);
    case TreeLanguage: case TreeVendor: case TreeDocumentType:
        return {node(receiver).names.at(op - TreeLanguage), Kind::GuidValue};
    case TreeIsClear: return {node(receiver).flags, Kind::I32};
    case TreeStartLine: case TreeStartColumn: case TreeEndLine: case TreeEndColumn:
        return {node(receiver).names.at(op - TreeStartLine), Kind::I32};
    case TreeConstant: {
        const auto type = arg(1);
        const auto& value = args.at(0);
        if (type == nothing || (value.bits && type != object && type != value.type) ||
            (!value.bits && (type == integer || type == boolean || type == static_cast<uint32_t>(Kind::Character))))
            invalid("System.ArgumentException");
        auto item = make(constant_expression, 9, type);
        item.value = value;
        item.has_value = true;
        return handle(add(std::move(item)));
    }
    case TreeDefault: case TreeEmpty:
        return handle(add(make(default_expr, 51, op == TreeEmpty ? nothing : arg(0))));
    case TreeParameter: {
        const auto type = arg(0);
        if (type == nothing) invalid("System.ArgumentException");
        auto item = make(parameter_expr, 38, type);
        item.name = args.at(1).bits;
        return handle(add(std::move(item)));
    }
    case TreeName: return {node(receiver).name, Kind::String};
    case TreeByRef: case TreeLifted: case TreeLiftedNull:
        // No admitted parameter is by-ref. All supported operators are non-lifted.
        return {0, Kind::I32};
    case TreeMethod: return {0, Kind::MethodInfo};
    case TreeConversion: return handle(0);
    case TreeReduceExtensions: return handle(receiver); // No user-defined Extension nodes.
    case TreeCanReduce: case TreeReduce: case TreeReduceChecked: {
        const auto& source = node(receiver);
        const auto* operation = tree_operator(source.operation);
        const bool compound = (source.identity == binary_expression || source.identity == unary_expression) &&
                              operation && operation->underlying != 255;
        if (op == TreeCanReduce) return {compound ? 1u : 0u, Kind::I32};
        if (!compound) {
            if (op == TreeReduceChecked) invalid("System.ArgumentException");
            return handle(receiver);
        }
        // Only parameter lvalues are admitted. Prefix and compound expressions
        // lower to an assignment of the corresponding non-mutating operation.
        const auto target = source.left;
        const auto type = source.type;
        const bool postfix = source.operation == 79 || source.operation == 80;
        const auto input = postfix ? add(make(parameter_expr, 38, type)) : target;
        const auto value = add(make(source.identity, operation->underlying, type, input, source.right));
        const auto write = add(make(binary_expression, 46, type, target, value));
        if (!postfix) return handle(write);
        // Postfix returns the saved value. Keep a distinct temporary identity
        // per reduction and use the ordinary block snapshot and budget checks.
        const auto vars = new_array(parameter_expr, 1);
        const auto body = new_array(expression, 3);
        set(vars, 0, input);
        set(body, 0, add(make(binary_expression, 46, type, input, target)));
        set(body, 1, write);
        set(body, 2, input);
        return control(TreeBlock, 0, {handle(vars), handle(body)});
    }
    case TreeBody: return handle(node(receiver).left);
    case TreeParameters: return handle(node(receiver).right);
    case TreeReturn: return {node(node(receiver).left).type, Kind::RuntimeType};
    case TreeTail: return {node(receiver).flags, Kind::I32};
    case TreeCount: return {static_cast<uint32_t>(length(node(receiver).left)), Kind::I32};
    case TreeItem: {
        const auto array = node(receiver).left;
        if (args.at(0).bits >= static_cast<uint32_t>(length(array))) invalid("System.ArgumentOutOfRangeException");
        return handle(get(array, static_cast<int32_t>(args.at(0).bits)));
    }
    case TreeUpdateLambda0: case TreeUpdateLambda1: case TreeUpdateLambda2:
    case TreeUpdatePredicate1: case TreeUpdatePredicate2: {
        const auto& original = node(receiver);
        const auto body = arg(0);
        auto array = args.at(1).bits;
        if (array && node(array).identity == parameter_view) array = node(array).left;
        const auto& before = node(node(original.right).left).names;
        if (body == original.left && (array ? node(array).names == before : before.empty())) return handle(receiver);
        return tree(TreeLambda0 + op - TreeUpdateLambda0, 0, {args[0], {original.name, Kind::String},
                    {original.flags, Kind::I32}, args[1]});
    }
    case TreeLambda: case TreeLambda0: case TreeLambda1: case TreeLambda2:
    case TreePredicate1: case TreePredicate2: {
        const auto body = arg(0);
        auto array = args.back().bits;
        if (array && node(array).identity == parameter_view) array = node(array).left;
        const auto count = array ? length(array) : 0;
        const bool predicate = op == TreePredicate1 || op == TreePredicate2;
        const auto arity = predicate ? op - TreePredicate1 + 1 : op - TreeLambda0;
        if (op != TreeLambda && (static_cast<uint32_t>(count) != arity || node(body).type != (predicate ? boolean : integer)))
            invalid("System.ArgumentException");
        const auto snapshot = new_array(parameter_expr, count);
        std::set<uint32_t> seen;
        for (int32_t i = 0; i < count; ++i) {
            const auto id = get(array, i);
            require(id);
            if (!seen.insert(id).second || (op != TreeLambda && node(id).type != integer))
                invalid("System.ArgumentException");
            set(snapshot, i, id);
        }
        Node list{Form::Array, snapshot};
        list.identity = parameter_view;
        auto item = make(lambda_expr, 18, 0, body, add(std::move(list)));
        if (args.size() == 3 && args[1].kind != Kind::String && args[1].kind != Kind::Null)
            item.flags = args[1].bits != 0;
        else if (args.size() >= 3) item.name = args.at(1).bits;
        if (args.size() == 4) item.flags = args.at(2).bits != 0;
        return handle(add(std::move(item)));
    }
    case TreeCondition: case TreeTypedCondition: case TreeUpdateCondition: {
        const auto test = arg(0), yes = arg(1), no = arg(2);
        const auto type = op == TreeTypedCondition ? arg(3) :
                          op == TreeUpdateCondition ? node(receiver).type : node(yes).type;
        const auto fits = [&](uint32_t branch) {
            if (op == TreeCondition) return node(branch).type == type;
            return type == nothing || type == node(branch).type ||
                   (type == object && node(branch).type == static_cast<uint32_t>(Kind::String));
        };
        if (node(test).type != boolean || !fits(yes) || !fits(no))
            invalid("System.ArgumentException");
        if (op == TreeUpdateCondition && node(receiver).left == test && node(receiver).right == yes &&
            node(receiver).names.at(0) == no) return handle(receiver);
        auto item = make(conditional_expr, 8, type, test, yes);
        item.names.push_back(no);
        return handle(add(std::move(item)));
    }
    case TreeTypeIs: case TreeTypeEqual: {
        auto item = make(type_binary_expr, op == TreeTypeIs ? 45u : 81u, boolean, arg(0));
        item.context = arg(1);
        return handle(add(std::move(item)));
    }
    default: break;
    }
    const bool update = op == TreeUpdateUnary || op == TreeUpdateBinary;
    const bool generic = op == TreeBinary || op == TreeUnary;
    const bool reference = op == TreeReferenceEqual || op == TreeReferenceNotEqual ||
                           (op == TreeUpdateBinary && node(receiver).flags == 1);
    const auto code = update ? node(receiver).operation : generic ? args.at(0).bits :
                      op == TreeReferenceEqual ? 13u : op == TreeReferenceNotEqual ? 35u : op - TreeOperator;
    if (op == TreeThrow || op == TreeRethrow || ((op == TreeUnary || op == TreeUpdateUnary) && code == 60)) {
        const auto value = op == TreeRethrow ? 0u : args.at(generic ? 1 : 0).bits;
        const auto type = update ? node(receiver).type : generic ? arg(2) :
            args.size() > (op == TreeRethrow ? 0u : 1u) ? arg(args.size() - 1) : nothing;
        if (value && (node(value).value_type || node(value).type == nothing)) invalid("System.ArgumentException");
        if (update && node(receiver).left == value) return handle(receiver);
        return handle(add(make(unary_expression, 60, type, value)));
    }
    if (code == 46 && (update || op == TreeBinary)) {
        if (update && args.at(1).bits) throw StorageError{5, "unsupported assignment conversion"};
        if (update && node(receiver).left == args[0].bits && node(receiver).right == args[2].bits)
            return handle(receiver);
        return control(TreeAssign, receiver, {args.at(update ? 0 : 1), args.at(2)});
    }
    const auto* item = tree_operator(code);
    if (!item) throw StorageError{5, "unsupported expression operation"};
    if (generic && (item->operands == 2) != (op == TreeBinary)) invalid("System.ArgumentException");
    const auto left = arg(generic ? 1 : 0);
    const auto input = node(left).type;
    const bool comparison = code == 13 || code == 15 || code == 16 || code == 20 || code == 21 || code == 35;
    const bool compound = item->underlying != 255;
    const bool conversion = code == 10 || code == 11 || code == 44 || code == 62;
    if (compound && node(left).identity != parameter_expr) invalid("System.ArgumentException");
    if (!update) {
        // Only an omitted/null MethodInfo resolves to an intrinsic. Lift-to-null
        // has no effect for our non-nullable operands.
        const size_t method = generic ? (op == TreeUnary ? 3u : 4u) :
                              item->operands == 1 ? (conversion ? 2u : 1u) : (comparison ? 3u : 2u);
        if (code != 7 && method < args.size() && args[method].bits)
            throw StorageError{5, "user-defined expression operator"};
        if ((compound || code == 7) && item->operands == 2) {
            const size_t lambda = generic ? 5u : (code == 7 ? 2u : 3u);
            if (lambda < args.size() && args[lambda].bits) {
                if (compound) invalid("System.InvalidOperationException");
                throw StorageError{5, "expression conversion lambda"};
            }
        }
    }
    const auto text = static_cast<uint32_t>(Kind::String);
    const auto scalar = [&](uint32_t type) {
        return type == integer || type == boolean || type == static_cast<uint32_t>(Kind::Character);
    };
    if (item->operands == 1) {
        if (update && node(receiver).left == left) return handle(receiver);
        uint32_t output = input;
        if (conversion) {
            output = update ? node(receiver).type : arg(generic ? 2 : 1);
            if (code == 44) {
                if (scalar(output) || output == nothing) invalid("System.ArgumentException");
                if (output != object && output != text) throw StorageError{5, "unsupported TypeAs target"};
            } else if (code == 62) {
                if (input != object || !scalar(output)) invalid("System.ArgumentException");
            } else if (output != input && input != object && output != object) {
                throw StorageError{5, "unsupported expression conversion"};
            }
        } else if (input == integer) {
            if (code == 83 || code == 84) invalid("System.InvalidOperationException");
        } else if (input == boolean) {
            if (code != 34 && code != 83 && code != 84) invalid("System.InvalidOperationException");
        } else throw StorageError{5, "unsupported unary expression input"};
        return handle(add(make(unary_expression, code, output, left)));
    }
    if (update && args.at(1).bits) throw StorageError{5, "unsupported operator conversion lambda"};
    const auto right = arg(generic || update ? 2 : 1);
    if (update && node(receiver).left == left && node(receiver).right == right) return handle(receiver);
    const auto other = node(right).type;
    if (reference || code == 7) {
        if (scalar(input) || (reference && scalar(other))) invalid("System.InvalidOperationException");
        if ((input != object && input != text) || (other != object && other != text))
            throw StorageError{5, "unsupported reference expression types"};
        const auto type = reference ? boolean : (input == other ? input : object);
        auto result = make(binary_expression, code, type, left, right);
        result.flags = reference ? 1u : 0u;
        return handle(add(std::move(result)));
    }
    if ((input != integer && input != boolean) || (other != integer && other != boolean))
        throw StorageError{5, "unsupported expression operands"};
    const auto operation = compound ? item->underlying : code;
    if (input != other || (input == integer && (operation == 3 || operation == 37)) ||
        (input == boolean && operation != 2 && operation != 3 && operation != 13 && operation != 14 &&
         operation != 35 && operation != 36 && operation != 37)) invalid("System.InvalidOperationException");
    return handle(add(make(binary_expression, code, comparison ? boolean : input, left, right)));
}

DynamicValue DynamicObjects::invoke(uint32_t op, uint32_t receiver, const std::vector<DynamicValue>& args,
                                    StringPool& strings) {
    const auto handle = [](uint32_t id) { return DynamicValue{id, Kind::DynamicHandle}; };
    const auto boolean = static_cast<uint32_t>(Kind::Boolean);
    if (op >= tree_operation) return tree(op, receiver, args);
    if (op >= local_ctor) {
        const Type kind{Kind::DynamicHandle, op - local_ctor};
        Node binder{Form::Binder};
        binder.identity = kind;
        binder.type = static_cast<uint32_t>(Kind::Object);
        if (kind == binary_binder || kind == unary_binder) {
            binder.operation = args.at(0).bits;
            check_operation(kind, binder.operation);
            if (binder.operation == 83 || binder.operation == 84) binder.type = boolean;
        } else if (kind == convert_binder) {
            binder.type = args.at(0).bits;
            require(binder.type);
            if (args.at(1).bits) binder.flags = 16;
        } else if (kind != meta_binder && kind != site_binder) {
            if (kind == delete_index || kind == delete_member) binder.type = static_cast<uint32_t>(Kind::VoidType);
            if (kind == get_member || kind == set_member || kind == delete_member || kind == invoke_member) {
                binder.name = args.at(0).bits;
                require(binder.name);
                if (args.at(1).bits) binder.flags = 0x10000;
            }
            if (kind == create_instance || kind == delete_index || kind == get_index || kind == set_index ||
                kind == invoke_member || kind == invoke_binder) {
                binder.left = args.back().bits;
                require(binder.left);
            }
        }
        return handle(add(std::move(binder)));
    }
    if (op >= Factory + binary_binder.token && op <= Factory + is_event.token)
        return handle(create_binder({Kind::DynamicHandle, op - Factory}, args, strings));
    switch (op) {
    case SiteBinder: {
        const auto id = node(receiver).left;
        return node(id).identity == site_binder ? node(id).value : handle(id);
    }
    case SiteUpdate: return handle(updates_.at(node(receiver).identity.token));
    case BindDelegate:
        // The supported C# binders use CallSiteBinder's default fast-path
        // hook. Returning null requests the ordinary rule binding path.
        if (node(receiver).form != Form::Binder) throw StorageError{5, "unsupported binder hook"};
        return handle(0);
    case UpdateLabel: {
        if (!update_label_) {
            Node label{Form::Expression};
            label.identity = label_target;
            label.type = static_cast<uint32_t>(Kind::VoidType);
            label.name = strings.create(u"CallSiteBinder.UpdateLabel");
            update_label_ = add(std::move(label));
        }
        return handle(update_label_);
    }
    case LabelName: return {node(receiver).name, Kind::String};
    case LabelType: return {node(receiver).type, Kind::RuntimeType};
    case Parameter:
        // A nameless parameter has the same type and value semantics as a
        // nameless variable. Dynamic sites separately verify their argument types.
        return control(TreeVariable, 0, args);
    case Label: {
        const auto type = args.at(0).bits;
        require(type);
        Node item{Form::Expression, 0, 0, type};
        item.identity = label_target;
        return handle(add(std::move(item)));
    }
    case ParameterView: {
        require(args.at(0).bits);
        Node view{Form::Array, args.at(0).bits};
        view.identity = parameter_view;
        return handle(add(std::move(view)));
    }
    case Test: case GotoValue: return handle(node(receiver).left);
    case IfTrue: case GotoTarget: return handle(node(receiver).right);
    case IfFalse: return handle(node(receiver).names.at(0));
    case TypeOperand: return {node(receiver).context, Kind::RuntimeType};
    case EmptyStrings:
        if (!empty_strings_) empty_strings_ = strings.new_array(0);
        return {empty_strings_, Kind::StringArray};
    case EmptyMetas:
        if (!empty_metas_) empty_metas_ = new_array(meta, 0);
        return handle(empty_metas_);
    case Combine: {
        auto result = empty();
        const auto id = args.at(0).bits;
        if (id) {
            const auto& items = node(id).names;
            charge(items.size());
            for (const auto child : items) {
                if (!child) continue;
                const auto limits = node(child).right;
                if (limits == empty_) continue;
                result = result == empty_ ? limits : add({Form::Merge, result, limits});
            }
        }
        return handle(result);
    }
    case Argument: {
        Node item{Form::Argument};
        item.flags = args.at(0).bits;
        item.name = args.at(1).bits;
        return handle(add(std::move(item)));
    }
    case BinderOperation: return {node(receiver).operation, Kind::I32};
    case BinderType: case ReturnType: return {node(receiver).type, Kind::RuntimeType};
    case CallInfoEquals: return {equal_call_info(receiver, args.at(0).bits, strings) ? 1u : 0u, Kind::I32};
    case CallInfoHash: return {hash_call_info(receiver, strings), Kind::I32};
    case Explicit: return {(node(receiver).flags & 16) ? 1u : 0u, Kind::I32};
    case InvokeOnGet: return {(node(receiver).flags & 64) ? 0u : 1u, Kind::I32};
    case BinderName: return {node(receiver).name, Kind::String};
    case IgnoreCase: return {node(receiver).flags >> 16, Kind::I32};
    case GotoKind: return {node(receiver).flags, Kind::I32};
    case UpdateExpression: {
        const auto type = args.at(0).bits;
        require(type);
        Node update{Form::Expression, 0, 0, type, 53}; // Goto CallSiteBinder.UpdateLabel
        update.identity = goto_expression;
        update.right = invoke(UpdateLabel, 0, {}, strings).bits;
        return handle(add(std::move(update)));
    }
    case InvokeFallback: case Defer: {
        const auto array = args.at(op == InvokeFallback || args.size() == 2 ? 1 : 0).bits;
        require(array);
        Node body{Form::Expression, receiver, 0, node(receiver).type, 50}; // Dynamic
        if (body.type == static_cast<uint32_t>(Kind::VoidType)) throw StorageError{5, "void dynamic expression"};
        body.identity = dynamic_expression;
        auto limits = empty();
        const auto append = [&](uint32_t id) {
            require(id);
            body.names.push_back(node(id).left);
            const auto current = node(id).right;
            if (current != empty_) limits = limits == empty_ ? current : add({Form::Merge, limits, current});
        };
        if (args.size() >= 2) append(args.at(0).bits);
        charge(node(array).names.size());
        for (auto child : node(array).names) append(child);
        return handle(add({Form::Meta, add(std::move(body)), limits}));
    }
    case BinderCallInfo: case MemberSource: case Left: case Operand: return handle(node(receiver).left);
    case Right: return handle(node(receiver).right);
    case BinderBind: {
        const auto target = args.at(0).bits;
        const auto values = args.at(1).bits;
        const auto kind = node(receiver).identity;
        if (kind == get_index || kind == invoke_member || kind == invoke_binder)
            return handle(bind(receiver, target, values, strings));
        const bool binary = kind == binary_binder || kind == set_member;
        if (!binary && kind != unary_binder && kind != convert_binder && kind != get_member)
            throw StorageError{5, "unsupported direct binder"};
        if ((values ? length(values) : 0) != (binary ? 1 : 0)) invalid("System.ArgumentException");
        return handle(bind(receiver, target, binary ? get(values, 0) : 0, strings));
    }
    case Bind: case Fallback: {
        const auto binder = op == Bind ? args.at(0).bits : receiver;
        require(binder);
        const auto kind = node(binder).identity;
        const size_t count = kind == set_index ? 3u :
            (kind == unary_binder || kind == get_member || kind == convert_binder) ? 1u : 2u;
        return handle(bind(binder, op == Bind ? receiver : args.at(0).bits,
                           count >= 2 ? args.at(1).bits : 0, strings, count == 3 ? args.at(2).bits : 0,
                           args.size() > count ? args.at(count).bits : 0));
    }
    case Expando: return handle(add({Form::Expando}));
    case ProviderMeta: {
        const auto expr = args.at(0).bits;
        require(expr);
        return handle(add({Form::Meta, expr, empty(), 0, 0, handle(receiver), true}));
    }
    case MemberNames: {
        // Ordinary metaobjects have no dynamic members. For an expando
        // preserve its member key snapshot independently of the provider.
        Node list{Form::MemberNames};
        const auto value = node(receiver).value;
        if (value.kind == Kind::DynamicHandle) list.names = node(value.bits).names;
        return handle(add(std::move(list)));
    }
    case MemberCount:
        require(args.at(0).bits);
        return {static_cast<uint32_t>(node(args[0].bits).names.size()), Kind::I32};
    case make_document: {
        require(args[0].bits);
        Node item{Form::Expression};
        item.identity = symbol_document;
        item.name = args[0].bits;
        item.names = {args.at(1).bits, args.at(2).bits, args.at(3).bits};
        return handle(add(std::move(item)));
    }
    case Constant: {
        const auto& value = args.at(0);
        const auto type = value.bits ? value.type : static_cast<uint32_t>(Kind::Object);
        return handle(add({Form::Expression, 0, 0, type, 9, value, true, value.value_type}));
    }
    case Empty: return handle(empty());
    case TypeRule: case InstanceRule: case ExpressionRule: {
        const auto expr = args.at(0).bits;
        require(expr);
        if (op == ExpressionRule) {
            if (node(expr).type != boolean) invalid("System.ArgumentException");
            return handle(add({Form::Custom, expr}));
        }
        if (op == TypeRule) {
            require(args.at(1).bits);
            return handle(add({Form::TypeTest, expr, 0, args[1].bits}));
        }
        return handle(add({Form::Instance, expr, 0, 0, 0, args.at(1)}));
    }
    case Merge: {
        const auto other = args.at(0).bits;
        require(other);
        if (receiver == empty_) return handle(other);
        if (other == empty_) return handle(receiver);
        return handle(add({Form::Merge, receiver, other}));
    }
    case ToExpression: return handle(to_expression(receiver));
    case Meta: case Create: {
        const auto expr = args.at(op == Create ? 1 : 0).bits;
        require(expr);
        const auto limits = op == Create ? empty() : args.at(1).bits;
        require(limits);
        const bool supplied = op == Create || args.size() == 3;
        const auto value = supplied ? args.at(op == Create ? 0 : 2) : DynamicValue{};
        const auto& source = node(expr);
        const auto runtime = supplied ? (source.value_type ? source.type : value.type) : 0;
        return handle(add({Form::Meta, expr, limits, runtime, 0, value, supplied}));
    }
    case HasValue: return {node(receiver).has_value ? 1u : 0u, Kind::I32};
    case Value: {
        const auto& item = node(receiver);
        if ((item.form == Form::Expression && !item.has_value) || item.value.kind == Kind::DynamicHandle)
            throw StorageError{5, "unsupported expression payload"};
        return item.value;
    }
    case Expression: return handle(node(receiver).left);
    case Restrictions: return handle(node(receiver).right);
    case NodeType: return {node(receiver).operation, Kind::I32};
    case RuntimeType: case ExpressionType:
        if (node(receiver).value.kind == Kind::DynamicHandle) throw StorageError{5, "external provider type"};
        if (op == ExpressionType && !node(receiver).type) throw StorageError{5, "external expression type"};
        return {node(receiver).type, Kind::RuntimeType};
    case LimitType: {
        const auto& item = node(receiver);
        if (item.value.kind == Kind::DynamicHandle) throw StorageError{5, "external provider type"};
        return {item.type ? item.type : node(item.left).type, Kind::RuntimeType};
    }
    case CallInfo: {
        require(args.at(1).bits);
        const auto& input = strings.array(args[1].bits);
        const auto count = args.at(0).bits;
        if (count > INT32_MAX || input.size() > count) invalid("System.ArgumentException");
        if (input.size() > remaining_) throw StorageError{7, "dynamic argument limit"};
        remaining_ -= input.size();
        for (auto name : input) require(name);
        Node list{Form::Names};
        list.names = input;
        return handle(add({Form::CallInfo, add(std::move(list)), 0, count}));
    }
    case Count: return {node(receiver).type, Kind::I32};
    case Names: return handle(node(receiver).left);
    case NameCount: return {static_cast<uint32_t>(node(receiver).names.size()), Kind::I32};
    case Name: {
        const auto& list = node(receiver).names;
        if (args.at(0).bits >= list.size()) invalid("System.ArgumentOutOfRangeException");
        return {list[args[0].bits], Kind::String};
    }
    default: throw StorageError{5, "unknown dynamic operation"};
    }
}

void DynamicObjects::append_roots(std::vector<uint64_t>& roots, uint32_t id) const {
    std::vector<uint32_t> todo{id};
    std::set<uint32_t> seen;
    while (!todo.empty()) {
        const auto current = todo.back();
        todo.pop_back();
        if (!current || !seen.insert(current).second) continue;
        const auto& item = node(current);
        if (item.left) todo.push_back(item.left);
        if (item.right) todo.push_back(item.right);
        if (item.value.kind == Kind::DynamicHandle) todo.push_back(item.value.bits);
        if (item.form == Form::Array || item.form == Form::Binder || item.identity == dynamic_expression ||
            item.identity == conditional_expr || item.identity == loop_expr || item.identity == switch_expr ||
            item.identity == try_expr || item.identity == handler)
            todo.insert(todo.end(), item.names.begin(), item.names.end());
        if (item.value.bits && (item.value.kind == Kind::Object || item.value.kind == Kind::Array))
            roots.push_back(item.value.bits);
    }
}

#include "vm/typed/expression_program.inc"

}  // namespace novaclr::vm::typed
