    case TreeCatchType: case TreeCatchVariable: case TreeMakeCatch: case TreeUpdateCatch: {
        const bool update = op == TreeUpdateCatch;
        const auto variable = update ? args.at(0).bits : op == TreeMakeCatch ? args.at(1).bits :
                              op == TreeCatchVariable ? arg(0) : 0u;
        const auto type = update ? node(receiver).type : op == TreeCatchVariable ? node(variable).type : arg(0);
        const auto body = arg(update || op == TreeMakeCatch ? 2 : 1);
        const auto filter = update ? args.at(1).bits : args.size() > 2 ? args.back().bits : 0u;
        if ((variable && node(variable).type != type) || (filter && node(filter).type != boolean))
            invalid("System.ArgumentException");
        if (update && node(receiver).left == body && node(receiver).right == variable &&
            node(receiver).names.at(0) == filter) return handle(receiver);
        auto item = make(handler, 0, type, body, variable);
        item.names.push_back(filter);
        return handle(add(std::move(item)));
    }
    case TreeCatchTest: return {node(receiver).type, Kind::RuntimeType};
    case TreeCatchFilter: case TreeCleanup: return handle(node(receiver).names.at(0));
    case TreeFaultBody: return handle(node(receiver).names.at(1));
    case TreeTry: case TreeTryFinally: case TreeFinally: case TreeFault: case TreeMakeTry: case TreeTryUpdate: {
        const bool update = op == TreeTryUpdate;
        const bool typed = op == TreeMakeTry;
        const auto body = arg(typed ? 1 : 0);
        const auto type = update ? node(receiver).type : typed && args[0].bits ? args[0].bits : node(body).type;
        const auto cleanup = typed || update ? args.at(2).bits :
                             op == TreeTryFinally || op == TreeFinally ? args.at(1).bits : 0u;
        const auto fault = typed || update ? args.at(3).bits : op == TreeFault ? args.at(1).bits : 0u;
        auto blocks = read(update ? args.at(1).bits : typed || op == TreeTry || op == TreeTryFinally ?
                           args.back().bits : 0u);
        if (fault ? cleanup || !blocks.empty() : !cleanup && blocks.empty()) invalid("System.ArgumentException");
        if (type != nothing && type != node(body).type) invalid("System.ArgumentException");
        for (const auto block : blocks) {
            const auto result = node(node(block).left).type;
            if (result != type && (type != nothing || (!update && (!typed || !args[0].bits))))
                invalid("System.ArgumentException");
        }
        if (update && node(receiver).left == body && node(receiver).names.at(0) == cleanup &&
            node(receiver).names.at(1) == fault && blocks == read(node(receiver).right)) return handle(receiver);
        auto item = make(try_expr, 61, type, body, view(handler_view, std::move(blocks)));
        item.names = {cleanup, fault};
        return handle(add(std::move(item)));
    }
    case TreeNewInit: case TreeNewBounds: case TreeUpdateArray: {
        const auto integer = static_cast<uint32_t>(Kind::I32);
        const bool update = op == TreeUpdateArray;
        const bool bounds = update ? node(receiver).operation == 33 : op == TreeNewBounds;
        const auto element = update ? integer : arg(0);
        auto values = read(arg(args.size() - 1));
        if (element == nothing || (bounds && values.empty())) invalid("System.ArgumentException");
        if (element != integer || (bounds && values.size() != 1))
            throw StorageError{5, "only one-dimensional Int32 array expressions are supported"};
        for (const auto value : values) {
            if (node(value).type != integer)
                invalid(bounds ? "System.ArgumentException" : "System.InvalidOperationException");
        }
        if (update && values == read(node(receiver).right)) return handle(receiver);
        return handle(add(make(new_array_expr, bounds ? 33 : 32, static_cast<uint32_t>(Kind::Array),
                               0, view(expression_view, std::move(values)))));
    }
    case TreeLength: case TreeArrayIndex: case TreeAccess: case TreeCallIndex: case TreeUpdateIndex: {
        const auto source = arg(0);
        const auto integer = static_cast<uint32_t>(Kind::I32);
        if (node(source).type != static_cast<uint32_t>(Kind::Array)) invalid("System.ArgumentException");
        if (op == TreeLength) return handle(add(make(unary_expression, 4, integer, source)));
        if (op == TreeArrayIndex) {
            const auto index = arg(1);
            if (node(index).type != integer) invalid("System.ArgumentException");
            return handle(add(make(binary_expression, 5, integer, source, index)));
        }
        auto indices = read(arg(1));
        if (indices.size() != 1 || node(indices.front()).type != integer) invalid("System.ArgumentException");
        const bool update = op == TreeUpdateIndex;
        if (update && source == node(receiver).left && indices == read(node(receiver).right)) return handle(receiver);
        const bool access = update ? node(receiver).identity == index_expression : op == TreeAccess;
        return handle(add(make(access ? index_expression : call_expression, access ? 55 : 6, integer, source,
                               view(expression_view, std::move(indices)))));
    }
    case TreeQuote: {
        const auto body = arg(0);
        if (node(body).identity != lambda_expr) invalid("System.ArgumentException");
        return handle(add(make(unary_expression, 40, 0, body)));
    }
    case explicit_lambda: {
        const auto type = arg(0);
        const auto shape = args.at(0).type;
        if (!shape || shape > 5) invalid("System.ArgumentException");
        const auto result = tree(TreeLambda + shape, 0, {args.begin() + 1, args.end()});
        nodes_[result.bits - 1].type = type;
        return result;
    }
