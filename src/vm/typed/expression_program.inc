// Included by dynamic_bind.cpp. Lower both Compile overloads to the same
// portable scalar program. All branches are checked even when never taken.
namespace {
enum StructuredInstruction : uint32_t {
    CheckArraySize = ExpressionProgram::Jump + 1,
    ReadInitializedArray, ReadZeroArray, TryBody, CatchBody, FinallyBody, FaultBody
};
}  // namespace

struct DynamicObjects::Compiler {
    DynamicObjects& objects;
    const Storage& storage;
    ExpressionProgram program{};
    std::vector<std::pair<uint32_t, uint32_t>> bindings{};
    struct Label {
        uint32_t id;
        uint32_t value;
        uint32_t pc = UINT32_MAX;
        std::vector<size_t> pending{};
    };
    std::vector<Label> labels{};
    size_t label_base = 0;
    bool filtered_body = false;
    uint32_t pending = 0;

    static constexpr auto integer = static_cast<uint32_t>(Kind::I32);
    static constexpr auto boolean = static_cast<uint32_t>(Kind::Boolean);
    static constexpr auto nothing = static_cast<uint32_t>(Kind::VoidType);

    const Node& node(uint32_t id) const { return objects.node(id); }

    const std::vector<uint32_t>& list(uint32_t view) const {
        return node(node(view).left).names;
    }

    uint32_t slot() {
        if (program.slots >= 4096) throw StorageError{7, "expression program slot limit"};
        return program.slots++;
    }

    uint32_t emit(uint32_t op, uint32_t dst, uint32_t left = 0, uint32_t right = 0) {
        if (program.code.size() >= 16384) throw StorageError{7, "expression program limit"};
        program.code.push_back({op, dst, left, right, pending});
        program.max_stack = std::max(program.max_stack, pending + 1);
        return dst;
    }

    uint32_t variable(uint32_t id) const {
        for (auto it = bindings.rbegin(); it != bindings.rend(); ++it)
            if (it->first == id) return it->second;
        invalid("System.InvalidOperationException");
    }

    size_t find_label(uint32_t id) const {
        for (auto i = labels.size(); i > label_base; --i)
            if (labels[i - 1].id == id) return i - 1;
        return labels.size();
    }

    void declare_label(uint32_t id, uint32_t value) {
        if (!id) return;
        if (find_label(id) != labels.size()) invalid("System.InvalidOperationException");
        if (labels.size() >= 256) throw StorageError{7, "expression label limit"};
        labels.push_back({id, value});
    }

    void mark(uint32_t id) {
        if (!id) return;
        auto& target = labels.at(find_label(id));
        if (target.pc != UINT32_MAX) invalid("System.InvalidOperationException");
        target.pc = static_cast<uint32_t>(program.code.size());
        for (const auto jump : target.pending) program.code[jump].dst = target.pc;
    }

    void bind(uint32_t id, uint32_t location) {
        const auto& p = node(id);
        if (p.identity != dynamic_detail::parameter_expr || (p.type != integer && p.type != boolean))
            throw StorageError{5, "unsupported expression variable"};
        bindings.emplace_back(id, location);
    }

    uint32_t lower(uint32_t id, uint32_t depth) {
        using namespace dynamic_detail;
        if (depth > 64) throw StorageError{7, "expression depth limit"};
        objects.charge(1);
        const auto& item = node(id);
        if (item.form != Form::Expression || (item.type != integer && item.type != boolean && item.type != nothing))
            throw StorageError{5, "unsupported expression result"};
        if (item.identity == parameter_expr) return emit(ExpressionProgram::Copy, slot(), variable(id));
        if (item.identity == default_expr || item.identity == debug_expression)
            return emit(ExpressionProgram::Literal, slot());
        if (item.identity == constant_expression) {
            if (!item.has_value || item.value.kind != Kind::Object || item.type == nothing)
                throw StorageError{5, "unsupported expression constant"};
            const auto value = storage.unbox(item.value.bits, static_cast<Kind>(item.type));
            return emit(ExpressionProgram::Literal, slot(), static_cast<uint32_t>(value));
        }
        if (item.identity == try_expr) {
            // Regions use absolute offsets into this program. Branch targets
            // declared outside the current region must not bypass cleanup.
            if (filtered_body) throw StorageError{5, "nested exception filter ordering"};
            const auto parent = label_base;
            label_base = labels.size();
            const auto& blocks = list(item.right);
            for (const auto block : blocks) {
                if (node(block).type != static_cast<uint32_t>(Kind::Object) &&
                    node(block).type != static_cast<uint32_t>(Kind::Exception))
                    throw StorageError{5, "unsupported catch type in expression"};
                if (node(block).names.at(0)) filtered_body = true;
            }
            const auto position = [&]() { return static_cast<uint32_t>(program.code.size()); };
            const auto result = slot();
            const auto start = position();
            emit(TryBody, result);
            emit(ExpressionProgram::Copy, result, lower(item.left, depth + 1));
            filtered_body = false;
            program.code[start].left = position();
            for (const auto block : blocks) {
                const auto& clause = node(block);
                const auto filter = clause.names.at(0);
                const auto at = position();
                emit(CatchBody, UINT32_MAX);
                if (filter) {
                    program.max_stack = std::max(program.max_stack, pending + 2);
                    program.code[at].dst = lower(filter, depth + 1);
                }
                program.code[at].left = position();
                emit(ExpressionProgram::Copy, result, lower(clause.left, depth + 1));
                program.code[at].right = position();
            }
            if (item.names.at(0) || item.names.at(1)) {
                const auto cleanup = item.names.at(0);
                const auto at = position();
                emit(cleanup ? FinallyBody : FaultBody, 0);
                lower(cleanup ? cleanup : item.names.at(1), depth + 1);
                program.code[at].right = position();
            }
            program.code[start].right = position();
            label_base = parent;
            return result;
        }
        // The new array is consumed at this site and cannot escape. Evaluate
        // every initializer in order before evaluating the index, including
        // elements whose values are never read. Capture those values in slots
        // immediately following the result, with no managed pointers in code.
        if ((item.identity == unary_expression && item.operation == 4) ||
            (item.identity == binary_expression && item.operation == 5) ||
            item.identity == index_expression || item.identity == call_expression) {
            const auto& source = node(item.left);
            if (source.identity != new_array_expr)
                throw StorageError{5, "only inline arrays in compiled expressions"};
            const bool init = source.operation == 32;
            const auto& initializers = list(source.right);
            const auto result = slot();
            uint32_t count = 0;
            if (init) {
                for (size_t i = 0; i < initializers.size(); ++i) slot();
                uint32_t next = result;
                for (const auto value : initializers)
                    emit(ExpressionProgram::Copy, ++next, lower(value, depth + 1));
                count = emit(ExpressionProgram::Literal, slot(), static_cast<uint32_t>(initializers.size()));
            } else {
                const auto size = lower(initializers.at(0), depth + 1);
                count = emit(CheckArraySize, slot(), size);
            }
            if (item.identity == unary_expression) return count;
            const auto index = item.identity == binary_expression ? item.right : list(item.right).at(0);
            ++pending;
            const auto offset = lower(index, depth + 1);
            --pending;
            return emit(init ? ReadInitializedArray : ReadZeroArray, result, offset, count);
        }
        if (item.identity == block_expr) {
            const auto outer = bindings.size();
            const auto targets = labels.size();
            for (const auto local : list(item.right)) bind(local, emit(ExpressionProgram::Literal, slot()));
            const auto& body = list(item.left);
            for (const auto child : body)
                if (node(child).identity == label_expr) declare_label(node(child).right, slot());
            auto result = body.empty() ? emit(ExpressionProgram::Literal, slot()) : 0u;
            for (const auto child : body) result = lower(child, depth + 1);
            bindings.resize(outer);
            labels.resize(targets);
            return result;
        }
        if (item.identity == loop_expr) {
            const auto targets = labels.size();
            const auto result = slot();
            const auto next = item.names.at(0);
            declare_label(item.right, result);
            declare_label(next, slot());
            mark(next);
            const auto start = static_cast<uint32_t>(program.code.size());
            lower(item.left, depth + 1);
            emit(ExpressionProgram::Jump, start);
            mark(item.right);
            labels.resize(targets);
            return result;
        }
        if (item.identity == goto_expression) {
            const auto target = find_label(item.right);
            if (target == labels.size()) invalid("System.InvalidOperationException");
            if (item.left) {
                const auto value = lower(item.left, depth + 1);
                emit(ExpressionProgram::Copy, labels[target].value, value);
            }
            if (labels[target].pc == UINT32_MAX) labels[target].pending.push_back(program.code.size());
            emit(ExpressionProgram::Jump, labels[target].pc);
            return slot(); // Unreachable fallthrough for a typed jump.
        }
        if (item.identity == label_expr) {
            const auto value = item.left ? lower(item.left, depth + 1) : emit(ExpressionProgram::Literal, slot());
            const auto target = find_label(item.right);
            if (target == labels.size()) return value;
            const auto result = emit(ExpressionProgram::Copy, labels[target].value, value);
            mark(item.right);
            return result;
        }
        if (item.identity == type_binary_expr) {
            lower(item.left, depth + 1); // The operand may have side effects.
            const auto type = node(item.left).type;
            const auto target = item.context;
            if (target != integer && target != boolean && target != nothing &&
                target != static_cast<uint32_t>(Kind::Object) && target != static_cast<uint32_t>(Kind::String))
                throw StorageError{5, "unsupported expression type test"};
            const bool match = type != nothing && (target == type ||
                (item.operation == 45 && target == static_cast<uint32_t>(Kind::Object)));
            return emit(ExpressionProgram::Literal, slot(), match);
        }
        if (item.identity == invocation_expr) {
            const auto& lambda = node(item.left);
            if (lambda.identity != lambda_expr) throw StorageError{5, "unsupported invocation target"};
            const auto& actual = list(item.right);
            const auto& formal = list(lambda.right);
            if (actual.size() != formal.size()) invalid("System.InvalidOperationException");
            std::vector<uint32_t> values;
            // Evaluate every input in the caller's lexical environment.
            for (const auto input : actual) values.push_back(lower(input, depth + 1));
            const auto outer = bindings.size();
            for (size_t i = 0; i < values.size(); ++i) bind(formal[i], values[i]);
            const auto saved = label_base;
            label_base = labels.size(); // A jump cannot cross a lambda boundary.
            const auto result = lower(lambda.left, depth + 1);
            label_base = saved;
            bindings.resize(outer);
            return result;
        }
        if (item.identity == switch_expr) {
            const auto value = lower(item.left, depth + 1);
            const auto result = slot();
            std::vector<size_t> done;
            for (const auto branch_id : list(item.right)) {
                const auto& branch = node(branch_id);
                std::vector<size_t> matches;
                for (const auto test_id : list(branch.right)) {
                    const auto test = lower(test_id, depth + 1);
                    const auto equal = emit(13, slot(), value, test);
                    matches.push_back(program.code.size());
                    emit(ExpressionProgram::SkipTrue, 0, equal);
                }
                const auto next = program.code.size();
                emit(ExpressionProgram::Jump, 0);
                for (const auto match : matches) program.code[match].dst = static_cast<uint32_t>(program.code.size());
                emit(ExpressionProgram::Copy, result, lower(branch.left, depth + 1));
                done.push_back(program.code.size());
                emit(ExpressionProgram::Jump, 0);
                program.code[next].dst = static_cast<uint32_t>(program.code.size());
            }
            if (item.names.at(0)) emit(ExpressionProgram::Copy, result, lower(item.names[0], depth + 1));
            for (const auto jump : done) program.code[jump].dst = static_cast<uint32_t>(program.code.size());
            return result;
        }
        if (item.identity == conditional_expr) {
            const auto test = lower(item.left, depth + 1);
            const auto result = slot();
            const auto branch = program.code.size();
            emit(ExpressionProgram::SkipFalse, 0, test);
            emit(ExpressionProgram::Copy, result, lower(item.right, depth + 1));
            const auto jump = program.code.size();
            emit(ExpressionProgram::Jump, 0);
            program.code[branch].dst = static_cast<uint32_t>(program.code.size());
            emit(ExpressionProgram::Copy, result, lower(item.names.at(0), depth + 1));
            program.code[jump].dst = static_cast<uint32_t>(program.code.size());
            return result;
        }
        if (item.identity != binary_expression && item.identity != unary_expression)
            throw StorageError{5, "unsupported expression node"};
        if (item.operation == 46) {
            const auto dst = variable(item.left);
            const auto value = lower(item.right, depth + 1);
            emit(ExpressionProgram::Copy, dst, value);
            return value;
        }
        const auto* op = tree_operator(item.operation);
        if (!op) throw StorageError{5, "unsupported expression operation"};
        const auto left = lower(item.left, depth + 1);
        if (item.operation == 3 || item.operation == 37) {
            const auto result = emit(ExpressionProgram::Copy, slot(), left);
            const auto branch = program.code.size();
            emit(item.operation == 3 ? ExpressionProgram::SkipFalse : ExpressionProgram::SkipTrue, 0, left);
            emit(ExpressionProgram::Copy, result, lower(item.right, depth + 1));
            program.code[branch].dst = static_cast<uint32_t>(program.code.size());
            return result;
        }
        uint32_t right = 0;
        if (op->operands == 2) {
            ++pending;
            right = lower(item.right, depth + 1);
            --pending;
        }
        const bool compound = op->underlying != 255;
        auto code = compound ? static_cast<uint32_t>(op->underlying) : item.operation;
        if (code == 34 && item.type == boolean) code = 84;
        const auto result = emit(code, slot(), left, right);
        if (compound) emit(ExpressionProgram::Copy, variable(item.left), result);
        return item.operation == 79 || item.operation == 80 ? left : result;
    }
};

ExpressionProgram DynamicObjects::compile(uint32_t id, uint32_t inputs, const Storage& storage, bool predicate) {
    Compiler compiler{*this, storage};
    const auto& lambda = node(id);
    if (lambda.identity != dynamic_detail::lambda_expr ||
        node(lambda.left).type != (predicate ? Compiler::boolean : Compiler::integer))
        throw StorageError{5, "unsupported expression delegate"};
    const auto& args = compiler.list(lambda.right);
    if (inputs == compile_inferred - compile_lambda) {
        if (args.size() > 2) throw StorageError{5, "unsupported expression delegate arity"};
        inputs = static_cast<uint32_t>(args.size());
    }
    if (args.size() != inputs) invalid("System.ArgumentException");
    for (const auto input : args) {
        if (node(input).type != Compiler::integer) invalid("System.ArgumentException");
        compiler.bind(input, compiler.slot());
    }
    compiler.program.inputs = inputs;
    compiler.program.result = compiler.lower(lambda.left, 0);
    return std::move(compiler.program);
}

int32_t ExpressionProgram::run(const std::vector<int32_t>& args, uint64_t& budget,
                               uint32_t method, uint32_t il) const {
    if (args.size() != inputs) throw StorageError{3, "invalid expression invocation"};
    if (budget < slots) throw StorageError{7, "instruction limit"};
    budget -= slots;
    std::vector<int32_t> values(slots);
    std::copy(args.begin(), args.end(), values.begin());
    // A filter in the .NET 10 interpreter runs on the throwing frame. A
    // failing binary arithmetic operation still has both operands there,
    // whereas array operations have popped theirs. Track the logical depth
    // even though the portable program itself uses registers.
    uint32_t fault_depth = 0;
    const auto execute = [&](auto&& self, size_t pc, size_t end, uint32_t extra) -> bool {
        while (pc < end) {
            if (!budget) throw StorageError{7, "instruction limit"};
            --budget;
            const auto& ins = code[pc++];
            if (extra && extra + ins.pending + 1 > max_stack) return false;
            if (ins.op == TryBody) {
                // Only managed failures can enter a filter or handler. Quota and
                // malformed-program errors abort the invocation unconditionally.
                const auto guarded = [&](size_t first, size_t last, uint32_t offset = 0) -> const char* {
                    try {
                        if (!self(self, first, last, offset)) return "filter stack exhausted";
                        return nullptr;
                    } catch (const StorageError& error) {
                        if (error.status != 6) throw;
                        return error.reason;
                    } catch (const ir::Error& error) {
                        if (error.status != 6) throw;
                        return error.reason;
                    }
                };
                auto fault = guarded(pc, ins.left);
                const auto retained = prefer_interpretation && fault_depth > ins.pending ?
                                      fault_depth - ins.pending : 0u;
                bool selected = false;
                for (size_t at = ins.left; at < ins.right;) {
                    if (!budget) throw StorageError{7, "instruction limit"};
                    --budget;
                    const auto& clause = code[at];
                    if (clause.op == CatchBody) {
                        if (fault && !selected && (clause.dst == UINT32_MAX ||
                            (!guarded(at + 1, clause.left, retained) &&
                             retained + clause.pending + 2 <= max_stack && values[clause.dst]))) {
                            selected = true;
                            fault = guarded(clause.left, clause.right);
                        }
                    } else if (clause.op == FinallyBody || (clause.op == FaultBody && fault)) {
                        self(self, at + 1, clause.right, 0);
                    }
                    at = clause.right;
                }
                if (fault) throw StorageError{6, fault};
                pc = ins.right;
                continue;
            }
            if (ins.op == Jump) { pc = ins.dst; continue; }
            if (ins.op == Literal) { values[ins.dst] = interp::signed_bits(ins.left); continue; }
            const auto a = values[ins.left];
            if (ins.op == SkipTrue || ins.op == SkipFalse) {
                if ((a != 0) == (ins.op == SkipTrue)) pc = ins.dst;
                continue;
            }
            const auto b = values[ins.right];
            auto& output = values[ins.dst];
            fault_depth = ins.pending;
            if (ins.op == 1 || ins.op == 12 || ins.op == 25 || ins.op == 27 || ins.op == 43)
                fault_depth += 2;
            // Use the same overflow, division and shift semantics as verified IL.
            switch (ins.op) {
            case CheckArraySize:
                if (a < 0) throw StorageError{6, "System.OverflowException"};
                if (a > (1 << 20)) throw StorageError{7, "expression array limit"};
                output = a;
                break;
            case ReadInitializedArray: case ReadZeroArray:
                if (a < 0 || a >= b) throw StorageError{6, "System.IndexOutOfRangeException"};
                output = ins.op == ReadZeroArray ? 0 : values.at(ins.dst + 1 + static_cast<uint32_t>(a));
                break;
            case 0: output = binary(method, il, 0x58, a, b); break;
            case 1: output = binary(method, il, 0xd6, a, b); break;
            case 2: output = a & b; break;
            case 10: case 11: case 29: case Copy: output = a; break;
            case 12: output = binary(method, il, 0x5b, a, b); break;
            case 13: output = a == b; break;
            case 14: output = a ^ b; break;
            case 15: output = a > b; break;
            case 16: output = a >= b; break;
            case 19: output = binary(method, il, 0x62, a, b); break;
            case 20: output = a < b; break;
            case 21: output = a <= b; break;
            case 25: output = binary(method, il, 0x5d, a, b); break;
            case 26: output = binary(method, il, 0x5a, a, b); break;
            case 27: output = binary(method, il, 0xd8, a, b); break;
            case 28: output = unary(method, il, 0x65, a); break;
            case 30: output = binary(method, il, 0xda, 0, a); break;
            case 34: case 82: output = ~a; break;
            case 35: output = a != b; break;
            case 36: output = a | b; break;
            case 41: output = binary(method, il, 0x63, a, b); break;
            case 42: output = binary(method, il, 0x59, a, b); break;
            case 43: output = binary(method, il, 0xda, a, b); break;
            case 49: output = binary(method, il, 0x59, a, 1); break;
            case 54: output = binary(method, il, 0x58, a, 1); break;
            case 83: output = a != 0; break;
            case 84: output = a == 0; break;
            default: throw StorageError{3, "invalid expression instruction"};
            }
        }
        return true;
    };
    execute(execute, 0, code.size(), 0);
    return values[result];
}
