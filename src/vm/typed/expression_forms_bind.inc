    if (owner == handler) {
        if (name == "get_Test") return match(rt, TreeCatchTest);
        if (name == "get_Body") return match(expression, TreeBody);
        if (name == "get_Filter") return match(expression, TreeCatchFilter);
        if (name == "get_Variable") return match(parameter_expr, TreeParameters);
        if (name == "Update")
            return match(handler, TreeUpdateCatch, {parameter_expr, expression, expression});
    }
    if (owner == try_expr) {
        if (name == "get_Body") return match(expression, TreeBody);
        if (name == "get_Finally") return match(expression, TreeCleanup);
        if (name == "get_Fault") return match(expression, TreeFaultBody);
        if (name == "get_Handlers") return match(handler_view, TreeParameters);
        if (name == "Update")
            return match(try_expr, TreeTryUpdate, {expression, handler_sequence, expression, expression});
    }
    if (owner == new_array_expr) {
        if (name == "get_Expressions") return match(expression_view, TreeParameters);
        if (name == "Update") return match(new_array_expr, TreeUpdateArray, {expression_sequence});
    }
    if (owner == index_expression || owner == call_expression) {
        if (name == "get_Arguments") return match(expression_view, TreeParameters);
        if (name == "get_ArgumentCount") return match(integer, TreeArgCount);
        if (name == "GetArgument") return match(expression, TreeGetArg, {integer});
        if (name == "Update") return match(owner, TreeUpdateIndex, {expression, expression_sequence});
    }
    if (owner == expression) {
        if (name == "Catch")
            return match(handler, TreeCatchType, {rt, expression}) ||
                   match(handler, TreeCatchType, {rt, expression, expression}) ||
                   match(handler, TreeCatchVariable, {parameter_expr, expression}) ||
                   match(handler, TreeCatchVariable, {parameter_expr, expression, expression});
        if (name == "MakeCatchBlock")
            return match(handler, TreeMakeCatch, {rt, parameter_expr, expression, expression});
        if (name == "TryCatch") return match(try_expr, TreeTry, {expression, handler_array});
        if (name == "TryFault") return match(try_expr, TreeFault, {expression, expression});
        if (name == "TryFinally") return match(try_expr, TreeFinally, {expression, expression});
        if (name == "TryCatchFinally")
            return match(try_expr, TreeTryFinally, {expression, expression, handler_array});
        if (name == "MakeTry")
            return match(try_expr, TreeMakeTry, {rt, expression, expression, expression, handler_sequence});
        if (name == "Quote") return match(unary_expression, TreeQuote, {expression});
        if (name == "ArrayLength") return match(unary_expression, TreeLength, {expression});
        if (name == "ArrayIndex" && match(binary_expression, TreeArrayIndex, {expression, expression})) return true;
        for (const auto seq : {expression_array, expression_sequence}) {
            if (name == "NewArrayInit" && match(new_array_expr, TreeNewInit, {rt, seq})) return true;
            if (name == "NewArrayBounds" && match(new_array_expr, TreeNewBounds, {rt, seq})) return true;
            if (name == "ArrayIndex" && match(call_expression, TreeCallIndex, {expression, seq})) return true;
            if (name == "ArrayAccess" && match(index_expression, TreeAccess, {expression, seq})) return true;
        }
        if (name == "Lambda" && !r.instantiated) {
            constexpr auto op = DynamicObjects::explicit_lambda;
            constexpr Type boolean{Kind::Boolean};
            for (const auto seq : {dynamic_detail::parameters, parameter_sequence}) {
                if (match(lambda_expr, op, {rt, expression, seq}) ||
                    match(lambda_expr, op, {rt, expression, boolean, seq})) return true;
            }
            return match(lambda_expr, op, {rt, expression, str, parameter_sequence}) ||
                   match(lambda_expr, op, {rt, expression, str, boolean, parameter_sequence});
        }
    }
