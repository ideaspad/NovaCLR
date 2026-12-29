// Included by linked_time_default.inc. All handles are local to this
// invocation. QCalls receive typed indices into live slots, never pointers.
enum class Tag : uint8_t {
    Null, Number, Type, Array, Text, Instance, Address, RuntimeHandle, NativeHandle,
    TablePointer, Cache, OutHandle, QType, Pointer,
    Value, Box, ForeignBox, Payload, RawObject, RawAddress, Auxiliary, Exposed, ExposedPointer, Delegate, Exception, Nullable
};

struct Item {
    Tag tag = Tag::Null;
    uint64_t bits = 0;
    uint32_t slot = 0;
    uint32_t word() const { return static_cast<uint32_t>(bits); }
    static Item number(uint64_t value) { return {Tag::Number, value}; }
    bool equal(Item other) const { return tag == other.tag && bits == other.bits && slot == other.slot; }
};

class Run {
    const Program& graph_;
    const Plan* plan_;
    uint64_t& budget_;
    const uint32_t depth_;
    LinkedTimeDefault::Trace* trace_;
    std::vector<Item> slots_{{}};
    std::vector<Item> arrays_{{}};
    LinkedTypeTest::Cache cache_{};
    Item stored_;
    const LinkedTimeDefault::InvokeComparison* invoke_ = nullptr;
    bool initializing_ = false;
    // Slot zero is the Int32 singleton. Its reference must remain non-null
    // in brtrue/brfalse, with the same identity as in the caller.
    Item comparer_instance() const { return {Tag::Instance, graph_.receiver.token + 1u}; }
    std::vector<Item> boxes_{{}};
    uint32_t foreign_handle_ = 0;

    bool enum_type_handle(uint32_t type_id) const {
        return type_id == graph_.element_handle() || (foreign_handle_ && type_id == foreign_handle_);
    }

    static void check(bool ok) { require(ok, "invalid comparer initializer operand"); }
    Item address(size_t index) const {
        check(index && index < slots_.size());
        return {Tag::Address, index};
    }
    Item& dereference(Item ref) {
        check(ref.tag == Tag::Address && ref.bits && ref.bits < slots_.size());
        return slots_[ref.word()];
    }
    Item read(Item value) { return value.tag == Tag::Address ? dereference(value) : value; }
    uint32_t id(Item pointer) const {
        check(pointer.tag == Tag::TablePointer && pointer.bits && !(pointer.bits & 7) &&
              (pointer.bits >> 3) <= UINT32_MAX);
        return static_cast<uint32_t>(pointer.bits >> 3);
    }
    void event(const Body& caller, const Instruction& ins, const Method& callee, const char* kind) {
        if (!trace_) return;
        if (trace_->size() >= 4096) throw metadata::ParseError{7, 0, "comparer initializer trace limit"};
        trace_->push_back({caller.fn.method, &ins, &callee, kind});
    }
    Item array(Item element = {}) {
        if (arrays_.size() >= 16) throw metadata::ParseError{7, 0, "comparer initializer array limit"};
        arrays_.push_back(element);
        return {Tag::Array, arrays_.size() - 1};
    }
    Item& element(Item value, Item index) {
        check(value.tag == Tag::Array && value.bits && value.bits < arrays_.size() &&
              index.tag == Tag::Number && !index.bits);
        return arrays_[value.word()];
    }
    Item& output(Item handle_value) {
        check(handle_value.tag == Tag::OutHandle);
        return dereference(address(handle_value.slot));
    }
    uint32_t qtype_id(Item value) {
        check(value.tag == Tag::QType && value.bits);
        const auto target = dereference(address(value.slot));
        check((target.tag == Tag::Type || target.tag == Tag::RuntimeHandle) && value.bits == target.bits);
        return value.word();
    }
    Item field(Member member, Item value) {
        const auto obj = read(value);
        switch (member) {
        case Member::Present:
            check(graph_.nullable && value.tag == Tag::Address && obj.tag == Tag::Nullable && obj.slot <= 1);
            return Item::number(obj.slot);
        case Member::Payload:
            check(graph_.nullable && value.tag == Tag::Nullable && obj.slot == 1);
            return Item::number(obj.bits);
        case Member::Comparison:
            check(graph_.comparison && obj.equal(comparer_instance()) && stored_.tag == Tag::Delegate);
            return stored_;
        case Member::ParentTable:
            check(graph_.target.enum_base && id(obj) == graph_.element_handle());
            return {Tag::TablePointer, table_id(graph_.target.enum_base)};
        case Member::Auxiliary:
            check(graph_.operation && enum_type_handle(id(obj)));
            return {Tag::Auxiliary, obj.bits};
        case Member::Runtime:
            check(obj.tag == Tag::RuntimeHandle && obj.bits);
            return {Tag::Type, obj.bits};
        case Member::Native:
            check(obj.tag == Tag::Type && obj.bits);
            return {Tag::TablePointer, table_id(obj.word())};
        case Member::Address:
            check(obj.tag == Tag::NativeHandle && obj.bits);
            return {Tag::TablePointer, obj.bits};
        case Member::Flags: {
            const auto type_id = id(obj);
            check(type_id == graph_.target.constraint || type_id == graph_.closed_face ||
                  type_id == graph_.element_handle());
            return Item::number(type_id == graph_.target.constraint ? 0x30u :
                                type_id == graph_.closed_face || graph_.nullable ? 0x10u : 0u);
        }
        default: throw metadata::ParseError{5, 0, "unsupported comparer field read"};
        }
    }
    void store(Member member, Item ref, Item value) {
        if (member == Member::Comparison) {
            check(graph_.comparison && ref.equal(comparer_instance()) && stored_.tag == Tag::Null &&
                  value.tag == Tag::Delegate && value.bits);
            stored_ = value;
            return;
        }
        auto& slot = dereference(ref);
        switch (member) {
        case Member::Runtime:
            check(slot.tag == Tag::RuntimeHandle && value.tag == Tag::Type && value.bits);
            slot.bits = value.bits;
            return;
        case Member::Address:
            check(slot.tag == Tag::NativeHandle && value.tag == Tag::TablePointer && value.bits);
            slot.bits = value.bits;
            return;
        case Member::TypeAddress:
        case Member::Pointer:
            check(slot.tag == (member == Member::Pointer ? Tag::OutHandle : Tag::QType) &&
                  value.tag == Tag::Pointer && !slot.slot && value.bits < slots_.size());
            slot.slot = value.word();
            return;
        case Member::Handle:
            check(slot.tag == Tag::QType && slot.slot);
            slot.bits = id(value);
            return;
        default: throw metadata::ParseError{5, 0, "unsupported comparer field write"};
        }
    }

#include "vm/typed/linked_enum_comparer_run.inc"
#include "vm/typed/linked_nullable_order_run.inc"

    Item service(const Body& caller, const Instruction& site, const Body& callee, const std::vector<Item>& args,
                 uint32_t depth) {
        if (callee.action == Action::InnerDefault || callee.action == Action::InnerCompare)
            return payload_call(caller, site, callee, args, depth);
        const auto& a = args.at(0);
        switch (callee.action) {
        case Action::Query:
            check(args.size() == 1 && site.op == 0x6f);
            return query(callee, a, depth);
        case Action::Invoke:
            check(graph_.comparison == &caller && invoke_ && site.op == 0x6f && args.size() == 3 &&
                  a.equal(stored_) && a.tag == Tag::Delegate && a.bits &&
                  args[1].tag == Tag::Number && args[2].tag == Tag::Number);
            return Item::number((*invoke_)(a.word(), args[1].word(), args[2].word()));
        case Action::Exception:
            // Use the linked framework exception projection. The checked
            // constructor consumes the parameter loaded from the source IL.
            check(graph_.comparison && site.op == 0x73 && args.size() == 1 && a.tag == Tag::Text);
            return {Tag::Exception, a.bits};
        case Action::AsObject: case Action::AsBytes: case Action::TableOf: case Action::Primitive:
            return enum_service(caller, site, callee, a);
        case Action::Pointer:
            if (graph_.operation && a.tag == Tag::Exposed) {
                const auto type_id = static_cast<uint32_t>(a.bits >> 3);
                check(!(a.bits & 7u) && (a.bits >> 3) <= UINT32_MAX &&
                      enum_type_handle(type_id) && site.operand >> 24 == 43);
                return {Tag::ExposedPointer, a.bits};
            }
            check(a.tag == Tag::Address && a.bits < slots_.size());
            return {Tag::Pointer, a.bits};
        case Action::Element: {
            const auto type_id = id(a);
            if (type_id == graph_.element_handle()) return Item::number(graph_.primitive ? graph_.primitive : 0x11);
            check(type_id == graph_.target.constraint || type_id == graph_.closed_face);
            return Item::number(0x12);
        }
        case Action::CastCache: {
            check(graph_.probe && a.tag == Tag::Cache);
            const auto source = id(args.at(1));
            const auto target = id(args.at(2));
            interp::Options options;
            options.budget = budget_;
            options.max_depth = depth_ - depth + 1;
            Interpreter machine{plan_, &cache_, target, source, &options, trace_};
            Arguments inputs{{{S::Table, 1}, {S::Native, table_id(source)}, {S::Native, table_id(target)}}};
            const auto answer = machine.run<false>(*graph_.probe, inputs, 1);
            check(answer.kind == S::Integer && machine.result.steps <= budget_);
            budget_ -= machine.result.steps;
            return Item::number(answer.value);
        }
        case Action::CanCast: {
            const auto source = id(a);
            const auto target = id(args.at(1));
            check(source == graph_.element_handle() && target == graph_.closed_face);
            if (graph_.nullable) {
                // Binding verified the value-type base chain, the empty
                // InterfaceImpl list and the exact constructed interface.
                check(target == (0xc0000000u | graph_.target.constraint));
                return Item::number(graph_.target.interface_spec != 0);
            }
            if (graph_.target.enum_tag) {
                // The binder checked the full Enum -> ValueType -> Object
                // chain and excluded all generic interface implementations.
                check(graph_.target.argument_module && target == (0xc0000000u | graph_.target.constraint));
                return Item::number(graph_.target.interface_spec != 0);
            }
            // The exact closed interface came from the source's InterfaceImpl
            // rows. Recheck both names and the inline value argument.
            const auto* local = graph_.target.argument_module;
            const auto& module = local ? *local : graph_.core;
            const auto& t = module.tables;
            Shape spec(module, t.blob(t.get(27, target & mask, 0)));
            uint32_t face = 0, value = 0;
            check(spec.take({0x15,0x12}));
            if (local) {
                check(target == (graph_.target.interface_spec | 0x80000000u) &&
                      spec.runtime(graph_.receiver.token & 1 ? "IEquatable`1" : "IComparable`1"));
            } else check(spec.type_def(face) && face == graph_.target.constraint);
            if (graph_.primitive) return Item::number(!local && spec.end({1, graph_.primitive}));
            check(spec.take({1,0x11}) && spec.type_def(value) && spec.end());
            return Item::number(value == graph_.target.element);
        }
        case Action::GetArguments:
            check(qtype_id(a) == graph_.target.constraint && args.at(2).equal(Item::number(1)));
            output(args.at(1)) = array({Tag::Type, graph_.target.parameter});
            return {};
        case Action::Instantiate:
        case Action::Create: {
            const auto open = qtype_id(a);
            const auto argument = graph_.nullable && callee.action == Action::Create
                ? graph_.nullable->payload : graph_.element_handle();
            check(args.at(2).equal(Item::number(1)) && args.at(1).tag == Tag::Address &&
                  id(dereference(args.at(1))) == argument);
            if (callee.action == Action::Instantiate) {
                check(open == graph_.target.constraint);
                output(args.at(3)) = {Tag::Type, graph_.closed_face};
            } else {
                check(open == graph_.prototype);
                const auto instance = comparer_instance();
                const auto& constructor = *graph_.constructor;
                event(caller, site, *constructor.fn.method, "enter");
                run(constructor, {instance}, depth + 1);
                event(caller, site, *constructor.fn.method, "return");
                output(args.at(3)) = instance;
            }
            return {};
        }
        default: throw metadata::ParseError{5, 0, "unbound comparer initializer service"};
        }
    }

    const Body& method(uint32_t token) const {
        const auto alias = graph_.aliases.find(token);
        const auto match = graph_.methods.find(alias == graph_.aliases.end() ? token : alias->second);
        require(match != graph_.methods.end(), "unsupported comparer initializer call");
        return match->second;
    }

    void invoke(const Body& caller, const Instruction& site, std::vector<Item>& stack, uint32_t depth) {
        const auto& declaration = method(site.operand);
        const auto& m = *declaration.fn.method;
        const bool construct = site.op == 0x73;
        const bool instance = (m.flags & 0x10) == 0;
        const auto count = m.parameter_count + (instance && !construct ? 1u : 0u);
        check(stack.size() >= count && (!construct || (instance && m.name == ".ctor")) &&
              (site.op != 0x6f || instance));
        std::vector<Item> args(stack.end() - count, stack.end());
        stack.resize(stack.size() - count);
        const bool reference = construct && graph_.comparison;
        if (reference) {
            if (&declaration == graph_.constructor) args.insert(args.begin(), comparer_instance());
            else check(declaration.action == Action::Exception);
        } else if (construct) {
            const auto tag = m.type == qtype ? Tag::QType : m.type == handle ? Tag::OutHandle :
                             m.type == native_type ? Tag::NativeHandle : Tag::RuntimeHandle;
            check(m.type == qtype || m.type == handle || m.type == native_type || m.type == type_handle);
            slots_.push_back({tag});
            args.insert(args.begin(), address(slots_.size() - 1));
        }
        if (site.op == 0x6f) check(!args.empty() && args.front().tag != Tag::Null);
        if (graph_.operation && !graph_.nullable) {
            scalar_arguments(caller, site, declaration, args);
        } else if (declaration.dispatch) {
            check(site.op == 0x6f && args.front().tag == Tag::Type);
        }
        const auto& callee = declaration.dispatch ? method(declaration.dispatch) : declaration;
        const bool managed = callee.action == Action::Managed || callee.action == Action::CastCache ||
            callee.action == Action::Query || callee.action == Action::InnerDefault ||
            callee.action == Action::InnerCompare;
        event(caller, site, *callee.fn.method, managed ? "enter" : "service");
        if (depth >= depth_) throw metadata::ParseError{7, 0, "comparer initializer call depth"};
        Item result;
        try {
            result = callee.action == Action::Managed ? run(callee, args, depth + 1) :
                service(caller, site, callee, args, depth + 1);
        } catch (...) {
            if (managed) event(caller, site, *callee.fn.method, "unwind");
            throw;
        }
        if (managed) event(caller, site, *callee.fn.method, "return");
        if (reference) {
            stack.push_back(callee.action == Action::Exception ? result : args.front());
        } else if (construct) {
            stack.push_back(slots_.back());
            slots_.pop_back();
        } else if (callee.returns) stack.push_back(result);
    }

    Item run(const Body& body, const std::vector<Item>& args, uint32_t depth) {
        if (depth > depth_ || depth > 48) throw metadata::ParseError{7, 0, "comparer initializer stack limit"};
        const auto& fn = body.fn;
        const auto& m = *fn.method;
        const auto base = slots_.size();
        const auto locals = base + args.size();
        check(args.size() == m.parameter_count + (m.flags & 0x10 ? 0u : 1u) && m.local_count <= 16);
        slots_.insert(slots_.end(), args.begin(), args.end());
        slots_.resize(locals + m.local_count);
        std::vector<Item> stack;
        const auto pop = [&]() {
            require(!stack.empty(), "comparer initializer stack underflow");
            const auto value = stack.back();
            stack.pop_back();
            return value;
        };
        size_t pc = 0;
        while (pc < fn.code.size()) {
            if (!budget_) throw metadata::ParseError{7, 0, "comparer initializer IL limit"};
            --budget_;
            const auto& ins = fn.code[pc++];
            const auto n = ins.operand;
            const auto op = ins.op;
            const auto local = locals + n;
            if ((op >= 2 && op <= 5) || op == 0x0e || op == 0x0f) {
                check(n < args.size());
                stack.push_back(op == 0x0f ? address(base + n) : slots_[base + n]);
            } else if ((op >= 6 && op <= 0x0d) || (op >= 0x11 && op <= 0x13)) {
                check(n < m.local_count);
                if (op == 0x12) stack.push_back(address(local));
                else if (op <= 9 || op == 0x11) stack.push_back(slots_[local]);
                else slots_[local] = pop();
            } else if (op >= 0x15 && op <= 0x20) {
                stack.push_back(Item::number(n));
            } else switch (op) {
            case 0x14: stack.push_back({}); break;
            case 0x25: check(!stack.empty()); stack.push_back(stack.back()); break;
            case 0x26: pop(); break;
            case 0x28: case 0x6f: case 0x73: invoke(body, ins, stack, depth); break;
            case 0x2a: {
                check(stack.size() == (body.returns ? 1u : 0u));
                auto result = body.returns ? pop() : Item{};
                if (&body == graph_.primitive_compare) {
                    check(result.tag == Tag::Number && result.bits <= UINT32_MAX);
                    result.tag = Tag::Payload;
                }
                check(result.tag != Tag::Address && result.tag != Tag::Pointer);
                slots_.resize(base);
                return result;
            }
            case 0x2b: case 0x38: pc = ins.target; break;
            case 0x2c: case 0x2d: {
                const auto value = pop();
                check(value.tag != Tag::Payload && value.tag != Tag::Value);
                if (bool(value.bits) == (op == 0x2d)) pc = ins.target;
                break;
            }
            case 0x2f: case 0x31: case 0x34: case 0x36: {
                const auto right = pop(), left = pop();
                if (integral_branch(body, op, left, right)) pc = ins.target;
                break;
            }
            case 0x2e: case 0x33: case 0xfe01: case 0xfe03: {
                const auto right = pop(), left = pop();
                if (left.tag == Tag::Payload || right.tag == Tag::Payload) {
                    const bool integer = &body == graph_.primitive_compare && graph_.primitive &&
                                         graph_.receiver == TimeComparerRequest::integer_equality(graph_.primitive);
                    check(op == 0xfe01 && left.tag == right.tag && (integer || graph_.enum_helper));
                    stack.push_back({integer ? Tag::Number : Tag::Payload, left.bits == right.bits});
                    break;
                }
                check(left.tag != Tag::Value && right.tag != Tag::Value);
                const bool equal = left.equal(right);
                if (op == 0xfe01) stack.push_back(Item::number(equal));
                else if (op == 0xfe03) stack.push_back(Item::number(left.bits > right.bits));
                else if (equal == (op == 0x2e)) pc = ins.target;
                break;
            }
            case 0x45: {
                const auto index = pop();
                check(graph_.operation && index.tag == Tag::Number);
                if (index.word() < ins.targets.size()) pc = ins.targets[index.word()];
                break;
            }
            case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c:
                stack.push_back(integral_load(body, pop(), op));
                break;
            case 0x50: {
                const auto value = pop();
                if (value.tag == Tag::ExposedPointer) {
                    const auto type_id = static_cast<uint32_t>(value.bits >> 3);
                    check(graph_.operation && !(value.bits & 7u) && (value.bits >> 3) <= UINT32_MAX &&
                          enum_type_handle(type_id));
                    stack.push_back({Tag::Type, type_id});
                } else stack.push_back(dereference(value));
                break;
            }
            case 0x59: {
                const auto right = pop(), left = pop();
                if (&body == graph_.primitive_compare) {
                    const auto tag = graph_.primitive ? graph_.primitive : graph_.target.enum_tag;
                    check(tag >= 4 && tag < 8 && left.tag == Tag::Payload && right.tag == Tag::Payload);
                } else check(graph_.operation && left.tag == Tag::Number && right.tag == Tag::Number);
                stack.push_back(Item::number(left.word() - right.word()));
                break;
            }
            case 0x61: case 0x63: case 0x64: {
                const auto right = pop(), left = pop();
                stack.push_back(enum_integer(body, op, left, right));
                break;
            }
            case 0x5f: {
                const auto right = pop(), left = pop();
                check(right.tag == Tag::Number && (left.tag == Tag::Number || left.tag == Tag::TablePointer));
                stack.push_back(Item::number(left.bits & right.bits));
                break;
            }
            case 0x69: case 0xd2: case 0xd3: case 0xe0: {
                auto value = pop();
                if (value.tag == Tag::Payload && op == 0x69) {
                    check(&body == graph_.primitive_hash);
                    stack.push_back({Tag::Payload, value.word()});
                    break;
                }
                check(value.tag == Tag::Number || (op == 0xe0 && value.tag == Tag::Address));
                if (op == 0xd2) value.bits &= 255;
                stack.push_back(value);
                break;
            }
            case 0x72: {
                metadata::UserStringHeap(graph_.core.pe).payload(n, m.il_offset + ins.il + 1, 256);
                stack.push_back({Tag::Text, n});
                break;
            }
            case 0x74: case 0x75: {
                const auto value = pop();
                const bool valid = value.tag == Tag::Null ||
                    (n == graph_.runtime && value.tag == Tag::Type) ||
                    (n == graph_.base_spec && value.equal(comparer_instance()));
                check(valid || op == 0x75);
                stack.push_back(valid ? value : Item{});
                break;
            }
            case 0x7a: {
                const auto error = pop();
                check(graph_.comparison && error.tag == Tag::Exception && stack.empty());
                event(body, ins, m, "throw");
                throw LinkedTimeDefault::NullComparison{
                    metadata::UserStringHeap(graph_.core.pe).read(error.word(), m.il_offset + ins.il, 256)};
            }
            case 0x7c: {
                const auto binding = graph_.fields.find(n);
                check(binding != graph_.fields.end());
                stack.push_back(enum_address(binding->second, pop()));
                break;
            }
            case 0x7b: case 0x7d: {
                const auto binding = graph_.fields.find(n);
                require(binding != graph_.fields.end(), "invalid comparer instance field");
                if (op == 0x7b) stack.push_back(field(binding->second, pop()));
                else {
                    const auto value = pop();
                    store(binding->second, pop(), value);
                }
                break;
            }
            case 0x7e:
                if (&body == graph_.getter && n == graph_.field) {
                    if (stored_.tag == Tag::Null) {
                        check(!initializing_);
                        initializing_ = true;
                        const auto& init = *graph_.initializer;
                        event(body, ins, *init.fn.method, "enter");
                        run(init, {}, depth + 1);
                        event(body, ins, *init.fn.method, "return");
                        initializing_ = false;
                    }
                    check(stored_.tag == Tag::Instance);
                    stack.push_back(stored_);
                } else {
                    const auto binding = graph_.fields.find(n);
                    check(binding != graph_.fields.end() && binding->second == Member::Table);
                    stack.push_back({Tag::Cache, 1});
                }
                break;
            case 0x80:
                check(&body == graph_.initializer && initializing_ && n == graph_.field &&
                      stored_.tag == Tag::Null);
                stored_ = pop();
                check(stored_.equal(comparer_instance()));
                break;
            case 0x8c:
                check(&body == (graph_.primitive ? graph_.operation : graph_.enum_helper) && graph_.variable == n);
                stack.push_back(value_box(pop()));
                break;
            case 0x8d:
                check(n == graph_.type && pop().equal(Item::number(1)));
                stack.push_back(array());
                break;
            case 0x8e: check(pop().tag == Tag::Array); stack.push_back(Item::number(1)); break;
            case 0x9a: {
                const auto index = pop();
                stack.push_back(element(pop(), index));
                break;
            }
            case 0xa2: {
                const auto value = pop(), index = pop();
                check(value.tag == Tag::Type);
                element(pop(), index) = value;
                break;
            }
            case 0xd0: {
                const auto token = graph_.literals.find(n);
                require(token != graph_.literals.end(), "invalid comparer type literal");
                stack.push_back({Tag::RuntimeHandle, token->second});
                break;
            }
            case 0xdd: case 0xde:
                check(m.has_sections && stack.empty());
                pc = ins.target;
                break;
            default: throw metadata::ParseError{5, ins.il, "unsupported comparer initialization path"};
            }
            require(stack.size() <= m.max_stack, "comparer initializer stack overflow");
        }
        throw metadata::ParseError{3, 0, "missing comparer initializer return"};
    }
public:
    Run(const Program& graph, const Plan* plan, uint64_t& budget, uint32_t depth, LinkedTimeDefault::Trace* trace)
        : graph_(graph), plan_(plan), budget_(budget), depth_(depth), trace_(trace) {}
    uint32_t create(uint32_t callback) {
        check(graph_.getter && graph_.comparison && !graph_.operation && !stored_.bits);
        const auto value = run(*graph_.getter, {callback ? Item{Tag::Delegate, callback} : Item{}}, 1);
        check(value.equal(comparer_instance()) && stored_.tag == Tag::Delegate && stored_.bits == callback);
        return stored_.word();
    }
    uint32_t compare(uint32_t callback, uint32_t x, uint32_t y, const LinkedTimeDefault::InvokeComparison& invoke) {
        check(graph_.comparison && callback && invoke);
        stored_ = {Tag::Delegate, callback};
        invoke_ = &invoke;
        const auto value = run(*graph_.comparison, {comparer_instance(), Item::number(x), Item::number(y)}, 1);
        check(value.tag == Tag::Number && value.bits <= UINT32_MAX);
        return value.word();
    }
    void execute(bool initialized) {
        check(graph_.getter && !graph_.operation);
        if (initialized) stored_ = comparer_instance();
        const auto value = run(*graph_.getter, {}, 1);
        check(value.equal(comparer_instance()) && value.equal(stored_));
    }
    uint32_t apply_nullable(const LinkedTimeDefault::OptionalValues& arguments,
                            const LinkedTimeDefault::Initialize& initialize) {
        check(graph_.nullable && graph_.operation && plan_ && initialize);
        initialize_ = &initialize;
        std::vector<Item> args{comparer_instance()};
        for (const auto& value : arguments)
            args.push_back({Tag::Nullable, value.value_or(0), static_cast<uint32_t>(value.has_value())});
        const auto result = run(*graph_.operation, args, 1);
        check(result.tag == Tag::Number && result.bits <= UINT32_MAX);
        return result.word();
    }
    uint32_t apply(const std::vector<uint64_t>& arguments) {
        check(graph_.operation && arguments.size() == graph_.operation->fn.method->parameter_count);
        std::vector<Item> args{comparer_instance()};
        for (const auto bits : arguments) args.push_back({Tag::Value, bits, graph_.target.element});
        const auto result = run(*graph_.operation, args, 1);
        check(result.tag == Tag::Payload && result.bits <= UINT32_MAX &&
              boxes_.size() == (graph_.enum_helper || graph_.primitive ? 3u : 2u));
        return result.word();
    }
    uint32_t enum_equals(uint64_t left_bits, uint32_t other_handle, uint64_t other_bits) {
        check(graph_.operation && graph_.enum_helper && graph_.target.enum_tag &&
              graph_.target.value && graph_.target.value->type == "System.Enum" &&
              graph_.target.value->name == "Equals");
        const auto self = value_box({Tag::Value, left_bits, graph_.target.element});
        Item other{};
        const bool same = other_handle == graph_.target.element_handle();
        if (other_handle) {
            if (same) {
                other = value_box({Tag::Value, other_bits, graph_.target.element});
            } else {
                foreign_handle_ = other_handle;
                boxes_.push_back({Tag::ForeignBox, 0, other_handle});
                other = {Tag::Box, boxes_.size() - 1};
            }
        }
        const auto result = run(method(graph_.target.value->token), {self, other}, 1);
        if (same) {
            check(result.tag == Tag::Payload && result.bits < 2 && boxes_.size() == 3u);
        } else {
            check(result.tag == Tag::Number && result.bits == 0 &&
                  boxes_.size() == (other_handle ? 3u : 2u));
        }
        return result.word();
    }
    uint32_t enum_hash(uint64_t bits) {
        check(graph_.operation && graph_.primitive_hash && graph_.target.enum_tag &&
              graph_.target.value && graph_.target.value->type == "System.Enum" &&
              graph_.target.value->name == "GetHashCode");
        const auto self = value_box({Tag::Value, bits, graph_.target.element});
        const auto result = run(method(graph_.target.value->token), {self}, 1);
        check(result.tag == Tag::Payload && result.bits <= UINT32_MAX && boxes_.size() == 2u);
        return result.word();
    }
};
