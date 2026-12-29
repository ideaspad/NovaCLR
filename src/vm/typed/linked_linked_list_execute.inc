// Included in novaclr::vm::typed::Executor (execute.cpp).
// Executes the verified .NET 10.0.14 System.Collections.dll +
// System.Private.CoreLib.dll IL graph for LinkedList<T>, LinkedListNode<T>,
// and LinkedList<T>.Enumerator directly against GC-managed Storage objects.

    struct LinkedListWord {
        enum Role : uint8_t {
            Empty, List, Node, Number, String, ItemAddr, EnumAddr, EnumVal,
            Array, Enumerable, BoxedInt, Comparer, TypeToken, TypeObj, ResMgr,
            Exception, CursorHandle
        };
        Role role = Empty;
        uint32_t bits = 0;
        Kind source_kind = Kind::Void;
    };
    using LinkedListArgs = std::array<LinkedListWord, 4>;

    struct LinkedListSourceCursor {
        Kind kind = Kind::Void;
        uint32_t source = 0;
        uint32_t index = 0;
        uint32_t node = 0;
        uint32_t head = 0;
        uint32_t current = 0;
        bool started = false;
        bool done = false;
        bool disposed = false;
    };

    struct LinkedListRuntime {
        Value& cursor;
        uint32_t sr_manager = 0;
        std::vector<LinkedListSourceCursor> cursors;
    };

    static bool linked_list_truthy(const LinkedListWord& w) {
        if (w.role == LinkedListWord::BoxedInt) return true;
        return w.bits != 0;
    }

    LinkedListWord linked_list_service(const LinkedLinkedList& graph, LinkedLinkedList::Target target,
                                       const LinkedListArgs& args, LinkedListRuntime& rt, Location site) {
        using G = LinkedLinkedList;
        using W = LinkedListWord;
        switch (target) {
        case G::ServiceTypeGetTypeFromHandle:
            if (args[0].role != W::TypeToken || args[0].bits != graph.fx_sr_type)
                site.error(3, "invalid LinkedList TypeFromHandle operand");
            return {W::TypeObj, args[0].bits};

        case G::ServiceResourceManagerCtor:
            if (args[0].role != W::TypeObj || args[0].bits != graph.fx_sr_type)
                site.error(3, "invalid LinkedList ResourceManager Type operand");
            return {W::ResMgr, args[0].bits};

        case G::ServiceResourceManagerGetString: {
            if (args[0].role != W::ResMgr || args[0].bits != graph.fx_sr_type ||
                args[1].role != W::String || !args[1].bits)
                site.error(3, "invalid LinkedList ResourceManager.GetString operands");
            const auto text = linked_resource(*graph.collections_module, graph.fx_sr_type,
                                              strings_.text(args[1].bits));
            return {W::String, strings_.create(text)};
        }

        case G::ServiceCoreInternalResource: {
            if (args[0].role != W::String || !args[0].bits)
                site.error(3, "invalid CoreLib SR resource key");
            const auto text = linked_resource(*graph.core_module, strings_.text(args[0].bits));
            return {W::String, strings_.create(text)};
        }

        case G::ServiceCoreSrFormat2: {
            if (args[0].role != W::String || !args[0].bits || args[1].role != W::String ||
                args[2].role != W::BoxedInt)
                site.error(3, "invalid CoreLib SR.Format operands");
            const uint32_t second = integer_text(strings_, args[2].bits);
            const uint32_t ids[2] = {args[1].bits, second};
            return {W::String, strings_.format(strings_.text(args[0].bits), ids, 2)};
        }

        case G::ServiceNewInvalidOp: {
            if (args[0].role != W::String) site.error(3, "invalid InvalidOperationException message");
            const auto id = exception_id("System.InvalidOperationException", site);
            auto& error = exception_types_.at(id - 1);
            error.arity = 1;
            error.message = args[0].bits;
            return {W::Exception, id};
        }

        case G::ServiceNewArg: {
            if (args[0].role != W::String) site.error(3, "invalid ArgumentException message");
            const auto id = exception_id("System.ArgumentException", site);
            auto& error = exception_types_.at(id - 1);
            error.arity = 1;
            error.message = args[0].bits;
            return {W::Exception, id};
        }

        case G::ServiceNewArgNull: {
            if (args[0].role != W::String) site.error(3, "invalid ArgumentNullException paramName");
            Call ctor{};
            ctor.builtin = Builtin::ExceptionCtor;
            ctor.id = static_cast<uint32_t>(ExceptionOp::Name);
            const auto ex = exception_extra(ctor, {}, {{args[0].bits, Kind::String}},
                                            site, "System.ArgumentNullException");
            return {W::Exception, ex.bits};
        }

        case G::ServiceNewArgOor3: {
            if (args[0].role != W::String || args[1].role != W::BoxedInt || args[2].role != W::String)
                site.error(3, "invalid ArgumentOutOfRangeException operands");
            Call ctor{};
            ctor.builtin = Builtin::ExceptionCtor;
            ctor.id = static_cast<uint32_t>(ExceptionOp::Actual);
            const auto boxed = storage_.box(interp::signed_bits(args[1].bits), Kind::I32);
            const auto ex = exception_extra(
                ctor, {},
                {{args[0].bits, Kind::String}, {boxed, Kind::Object}, {args[2].bits, Kind::String}},
                site, "System.ArgumentOutOfRangeException");
            return {W::Exception, ex.bits};
        }

        case G::ServiceStringLength: {
            if (args[0].role != W::String) site.error(3, "invalid String.get_Length receiver");
            if (!args[0].bits) site.error(6, "System.NullReferenceException");
            return {W::Number, static_cast<uint32_t>(strings_.text(args[0].bits).size())};
        }

        case G::ServiceStringEqualsHelper: {
            if (args[0].role != W::String || args[1].role != W::String || !args[0].bits || !args[1].bits)
                site.error(3, "invalid String.EqualsHelper operands");
            return {W::Number, static_cast<uint32_t>(strings_.equal(args[0].bits, args[1].bits))};
        }

        case G::ServiceEnumOpen: {
            if (args[0].role != W::Enumerable) site.error(3, "invalid LinkedList enumerable source");
            if (!args[0].bits) site.error(6, "System.NullReferenceException");
            LinkedListSourceCursor cur{};
            cur.kind = args[0].source_kind;
            cur.source = args[0].bits;
            if (cur.kind == Kind::LinkedList) {
                cur.head = LinkedListStorage::list_head(storage_, cur.source, graph.element);
                cur.node = cur.head;
            } else if (cur.kind == Kind::Array && graph.element == 8u) {
                (void)storage_.length(cur.source);
            } else if (cur.kind == Kind::StringArray && graph.element == 14u) {
                (void)strings_.array_length(cur.source);
            } else if (cur.kind == Kind::IntList && graph.element == 8u) {
                (void)int_lists_.length(cur.source);
            } else {
                site.error(5, "unsupported IEnumerable<T> source for LinkedList<T>");
            }
            rt.cursors.push_back(cur);
            return {W::CursorHandle, static_cast<uint32_t>(rt.cursors.size())};
        }

        case G::ServiceEnumMoveNext: {
            if (args[0].role != W::CursorHandle || !args[0].bits || args[0].bits > rt.cursors.size())
                site.error(3, "invalid LinkedList source cursor");
            auto& cur = rt.cursors[args[0].bits - 1];
            if (cur.done) return {W::Number, 0};
            if (cur.kind == Kind::LinkedList) {
                if (!cur.node) {
                    cur.done = true;
                    return {W::Number, 0};
                }
                cur.current = LinkedListStorage::node_item(storage_, cur.node, graph.element);
                cur.node = LinkedListStorage::node_next(storage_, cur.node, graph.element);
                if (cur.node == cur.head) cur.node = 0;
                cur.started = true;
                return {W::Number, 1};
            }
            if (cur.kind == Kind::Array) {
                const auto len = static_cast<uint32_t>(storage_.length(cur.source));
                if (cur.index >= len) { cur.done = true; return {W::Number, 0}; }
                cur.current = static_cast<uint32_t>(storage_.element(cur.source, static_cast<int32_t>(cur.index++)));
                cur.started = true;
                return {W::Number, 1};
            }
            if (cur.kind == Kind::StringArray) {
                const auto len = static_cast<uint32_t>(strings_.array_length(cur.source));
                if (cur.index >= len) { cur.done = true; return {W::Number, 0}; }
                cur.current = strings_.element(cur.source, static_cast<int32_t>(cur.index++));
                cur.started = true;
                return {W::Number, 1};
            }
            if (cur.kind == Kind::IntList) {
                const auto len = static_cast<uint32_t>(int_lists_.length(cur.source));
                if (cur.index >= len) { cur.done = true; return {W::Number, 0}; }
                cur.current = static_cast<uint32_t>(int_lists_.item(cur.source, static_cast<int32_t>(cur.index++)));
                cur.started = true;
                return {W::Number, 1};
            }
            site.error(3, "invalid LinkedList source cursor kind");
        }

        case G::ServiceEnumCurrent: {
            if (args[0].role != W::CursorHandle || !args[0].bits || args[0].bits > rt.cursors.size())
                site.error(3, "invalid LinkedList source cursor");
            const auto& cur = rt.cursors[args[0].bits - 1];
            return {graph.element == 8u ? W::Number : W::String, cur.current};
        }

        case G::ServiceEnumDispose: {
            if (args[0].role != W::CursorHandle || !args[0].bits || args[0].bits > rt.cursors.size())
                site.error(3, "invalid LinkedList source cursor");
            rt.cursors[args[0].bits - 1].disposed = true;
            return {};
        }

        default:
            site.error(3, "unsupported LinkedList service target");
        }
    }

    LinkedListWord linked_list_body(const LinkedLinkedList& graph, LinkedLinkedList::Target target,
                                    LinkedListArgs args, LinkedListRuntime& rt, uint32_t depth, Location site) {
        using G = LinkedLinkedList;
        using F = G::Field;
        using W = LinkedListWord;
        if (!depth) site.error(7, "LinkedList call depth");
        const auto& body = graph.bodies[target];
        const auto& method = *body.fn.method;
        const bool is_str = graph.element == 14u;
        const W::Role item_role = is_str ? W::String : W::Number;

        W stack[8]{};
        W locals[3]{};
        size_t sp = 0;
        const auto push = [&](W word) {
            if (sp == 8 || word.role == W::Empty) site.error(3, "invalid LinkedList stack push");
            stack[sp++] = word;
        };
        const auto pop = [&]() {
            if (!sp) site.error(3, "invalid LinkedList stack pop");
            return stack[--sp];
        };
        const auto take = [&](W::Role role) {
            const auto w = pop();
            if (w.role != role) site.error(3, "invalid LinkedList operand role");
            return w;
        };
#ifdef NOVACLR_BCL_AUDIT
        const auto* digest = body.image->sha256.data();
        const auto emit_fault = [&](const Instruction& ins) {
            priority_linked(digest, method.token, ins.il, 0, digest, method.token,
                            method.type.c_str(), method.name.c_str(), "throw");
        };
#endif
        const auto read_field = [&](F f, const W& owner, const Instruction& ins) -> W {
            const auto fail_null = [&]() {
#ifdef NOVACLR_BCL_AUDIT
                emit_fault(ins);
#endif
                Location{method.token, ins.il, body.image}.error(6, "System.NullReferenceException");
            };
            switch (f) {
            case F::ListHead:
                if (owner.role != W::List) site.error(3, "invalid ListHead owner");
                if (!owner.bits) fail_null();
                return {W::Node, LinkedListStorage::list_head(storage_, owner.bits, graph.element)};
            case F::ListCount:
                if (owner.role != W::List) site.error(3, "invalid ListCount owner");
                if (!owner.bits) fail_null();
                return {W::Number, LinkedListStorage::list_count(storage_, owner.bits, graph.element)};
            case F::ListVersion:
                if (owner.role != W::List) site.error(3, "invalid ListVersion owner");
                if (!owner.bits) fail_null();
                return {W::Number, LinkedListStorage::list_version(storage_, owner.bits, graph.element)};
            case F::NodeList:
                if (owner.role != W::Node) site.error(3, "invalid NodeList owner");
                if (!owner.bits) fail_null();
                return {W::List, LinkedListStorage::node_list(storage_, owner.bits, graph.element)};
            case F::NodeNext:
                if (owner.role != W::Node) site.error(3, "invalid NodeNext owner");
                if (!owner.bits) fail_null();
                return {W::Node, LinkedListStorage::node_next(storage_, owner.bits, graph.element)};
            case F::NodePrev:
                if (owner.role != W::Node) site.error(3, "invalid NodePrev owner");
                if (!owner.bits) fail_null();
                return {W::Node, LinkedListStorage::node_prev(storage_, owner.bits, graph.element)};
            case F::NodeItem:
                if (owner.role != W::Node) site.error(3, "invalid NodeItem owner");
                if (!owner.bits) fail_null();
                return {item_role, LinkedListStorage::node_item(storage_, owner.bits, graph.element)};
            case F::EnumList:
                if (owner.role != W::EnumAddr) site.error(3, "invalid EnumList owner");
                return {W::List, rt.cursor.bits};
            case F::EnumNode:
                if (owner.role != W::EnumAddr) site.error(3, "invalid EnumNode owner");
                return {W::Node, rt.cursor.index};
            case F::EnumVersion:
                if (owner.role != W::EnumAddr) site.error(3, "invalid EnumVersion owner");
                return {W::Number, rt.cursor.count};
            case F::EnumCurrent:
                if (owner.role != W::EnumAddr) site.error(3, "invalid EnumCurrent owner");
                return {item_role, rt.cursor.high};
            case F::EnumIndex:
                if (owner.role != W::EnumAddr) site.error(3, "invalid EnumIndex owner");
                return {W::Number, rt.cursor.field};
            default:
                site.error(3, "unexpected LinkedList ldfld");
            }
        };

        const auto write_field = [&](F f, const W& owner, const W& val, const Instruction& ins) {
            const auto fail_null = [&]() {
#ifdef NOVACLR_BCL_AUDIT
                emit_fault(ins);
#endif
                Location{method.token, ins.il, body.image}.error(6, "System.NullReferenceException");
            };
            switch (f) {
            case F::ListHead:
                if (owner.role != W::List || val.role != W::Node) site.error(3, "invalid ListHead write");
                if (!owner.bits) fail_null();
                LinkedListStorage::set_list_head(storage_, owner.bits, graph.element, val.bits);
                break;
            case F::ListCount:
                if (owner.role != W::List || val.role != W::Number) site.error(3, "invalid ListCount write");
                if (!owner.bits) fail_null();
                LinkedListStorage::set_list_count(storage_, owner.bits, graph.element, val.bits);
                break;
            case F::ListVersion:
                if (owner.role != W::List || val.role != W::Number) site.error(3, "invalid ListVersion write");
                if (!owner.bits) fail_null();
                LinkedListStorage::set_list_version(storage_, owner.bits, graph.element, val.bits);
                break;
            case F::NodeList:
                if (owner.role != W::Node || val.role != W::List) site.error(3, "invalid NodeList write");
                if (!owner.bits) fail_null();
                LinkedListStorage::set_node_list(storage_, owner.bits, graph.element, val.bits);
                break;
            case F::NodeNext:
                if (owner.role != W::Node || val.role != W::Node) site.error(3, "invalid NodeNext write");
                if (!owner.bits) fail_null();
                LinkedListStorage::set_node_next(storage_, owner.bits, graph.element, val.bits);
                break;
            case F::NodePrev:
                if (owner.role != W::Node || val.role != W::Node) site.error(3, "invalid NodePrev write");
                if (!owner.bits) fail_null();
                LinkedListStorage::set_node_prev(storage_, owner.bits, graph.element, val.bits);
                break;
            case F::NodeItem:
                if (owner.role != W::Node || val.role != item_role) site.error(3, "invalid NodeItem write");
                if (!owner.bits) fail_null();
                LinkedListStorage::set_node_item(storage_, owner.bits, graph.element, val.bits);
                break;
            case F::EnumList:
                if (owner.role != W::EnumAddr || val.role != W::List) site.error(3, "invalid EnumList write");
                rt.cursor.bits = val.bits;
                break;
            case F::EnumNode:
                if (owner.role != W::EnumAddr || val.role != W::Node) site.error(3, "invalid EnumNode write");
                rt.cursor.index = val.bits;
                break;
            case F::EnumVersion:
                if (owner.role != W::EnumAddr || val.role != W::Number) site.error(3, "invalid EnumVersion write");
                rt.cursor.count = val.bits;
                break;
            case F::EnumCurrent:
                if (owner.role != W::EnumAddr || val.role != item_role) site.error(3, "invalid EnumCurrent write");
                rt.cursor.high = val.bits;
                break;
            case F::EnumIndex:
                if (owner.role != W::EnumAddr || val.role != W::Number) site.error(3, "invalid EnumIndex write");
                rt.cursor.field = val.bits;
                break;
            default:
                site.error(3, "unexpected LinkedList stfld");
            }
        };

        // For ListCtorEnumerable's finally handler: remember pending leave destination.
        bool in_finally = false;
        size_t leave_target = 0;

        for (size_t pc = 0; pc < body.fn.code.size();) {
            if (!remaining_) site.error(7, "LinkedList instruction budget");
            --remaining_;
            const size_t cur_pc = pc;
            const auto field_slot = body.fields[cur_pc];
            const auto& ins = body.fn.code[pc++];
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04:
                push(args.at(ins.operand));
                break;
            case 0x06: case 0x07: case 0x08:
                push(locals[ins.operand]);
                break;
            case 0x0a: case 0x0b: case 0x0c:
                locals[ins.operand] = pop();
                break;
            case 0x0f: {
                // ldarga.s 1 in GenericEqualityComparer<T>.Equals
                const auto& a = args.at(ins.operand);
                if (a.role != item_role) site.error(3, "invalid LinkedList ldarga");
                push({W::ItemAddr, a.bits});
                break;
            }
            case 0x10: {
                // starg.s 2 in CopyTo
                args.at(ins.operand) = take(W::Number);
                break;
            }
            case 0x14: {
                // ldnull: infer exact null role from surrounding target/field semantics
                W::Role role = W::Node;
                if (target == G::SrGetResourceString || target == G::CoreSrGetResourceString) role = W::String;
                else if (target == G::NodeInvalidate && field_slot == F::NoField) {
                    // Look ahead at the stfld immediately following ldnull in Invalidate
                    const auto next_f = body.fields.at(pc);
                    role = (next_f == F::NodeList) ? W::List : W::Node;
                }
                push({role, 0});
                break;
            }
            case 0x16: case 0x17:
                push({W::Number, ins.operand});
                break;
            case 0x25: {
                const auto w = pop();
                push(w);
                push(w);
                break;
            }
            case 0x26:
                (void)pop();
                break;
            case 0x28: case 0x6f: case 0x73: {
                const auto child = body.calls.at(cur_pc);
                if (child >= G::Size || !graph.bodies[child].fn.method)
                    site.error(3, "unbound LinkedList call");
                const auto& cm = *graph.bodies[child].fn.method;
                const bool service = child >= G::FirstService;
                if (!service && depth <= 1) site.error(7, "LinkedList nested call depth");

                LinkedListArgs cargs{};
                uint32_t allocated_obj = 0;
                if (ins.op == 0x73) {
                    const auto pcount = cm.parameter_count;
                    if (pcount > sp || pcount > 3) site.error(3, "invalid LinkedList newobj args");
                    if (service) {
                        for (size_t i = pcount; i > 0; --i) cargs[i - 1] = pop();
                    } else if (child == G::NodeCtorInternal) {
                        for (size_t i = pcount; i > 0; --i) cargs[i] = pop();
                        allocated_obj = LinkedListStorage::allocate_node(storage_, graph.element);
                        cargs[0] = {W::Node, allocated_obj};
                    } else if (child == G::EnumCtor) {
                        cargs[1] = take(W::List);
                        rt.cursor = {0, Kind::LinkedListEnumerator};
                        rt.cursor.sql_present = is_str;
                        cargs[0] = {W::EnumAddr, 0};
                    } else {
                        site.error(3, "unsupported LinkedList newobj target");
                    }
                } else {
                    const bool has_this = (cm.flags & 0x10u) == 0u;
                    const size_t total = cm.parameter_count + (has_this ? 1u : 0u);
                    if (total > sp || total > cargs.size()) site.error(3, "invalid LinkedList call args");
                    for (size_t i = total; i > 0; --i) cargs[i - 1] = pop();
                    // Constrained IEquatable<String>.Equals dereferences ItemAddr -> String
                    if (target == G::CoreEqEquals && child == G::CoreItemEquals && is_str) {
                        if (cargs[0].role != W::ItemAddr) site.error(3, "invalid constrained String receiver");
                        cargs[0] = {W::String, cargs[0].bits};
                    }
                    if (ins.op == 0x6f && has_this && !ins.constraint &&
                        cargs[0].role != W::EnumAddr && !cargs[0].bits) {
#ifdef NOVACLR_BCL_AUDIT
                        emit_fault(ins);
#endif
                        Location{method.token, ins.il, body.image}.error(6, "System.NullReferenceException");
                    }
                }

#ifdef NOVACLR_BCL_AUDIT
                const auto* cdigest = graph.bodies[child].image->sha256.data();
                const auto emit_call = [&](const char* stage) {
                    priority_linked(digest, method.token, ins.il, ins.operand, cdigest, cm.token,
                                    cm.type.c_str(), cm.name.c_str(), stage);
                };
                priority_trace(method.type.c_str(), method.name.c_str(), method.token, ins.il, ins.op, ins.operand);
                emit_call(service ? "service" : "enter");
#endif
                W res{};
                if (service) {
                    res = linked_list_service(graph, child, cargs, rt, site);
                } else {
                    const auto run_child = [&]() {
                        return linked_list_body(graph, child, cargs, rt, depth - 1, site);
                    };
                    // Handle ListCtorEnumerable's finally block if an exception escapes try
                    const bool has_finally = target == G::ListCtorEnumerable && !in_finally &&
                                             cur_pc >= body.fn.handlers[0].begin && cur_pc < body.fn.handlers[0].end;
                    try {
                        res = run_child();
                    } catch (...) {
#ifdef NOVACLR_BCL_AUDIT
                        emit_call("unwind");
#endif
                        if (has_finally && locals[0].role == W::CursorHandle && locals[0].bits) {
                            LinkedListArgs dargs{};
                            dargs[0] = locals[0];
                            (void)linked_list_service(graph, G::ServiceEnumDispose, dargs, rt, site);
                        }
                        throw;
                    }
#ifdef NOVACLR_BCL_AUDIT
                    emit_call("return");
#endif
                }
                if (ins.op == 0x73 && !service) {
                    if (child == G::NodeCtorInternal) push({W::Node, allocated_obj});
                    else if (child == G::EnumCtor) push({W::EnumVal, 0});
                } else if (res.role != W::Empty) {
                    push(res);
                }
                break;
            }
            case 0x2a:
                if (sp == 0) return {};
                if (sp == 1) return pop();
                site.error(3, "invalid LinkedList return stack");
            case 0x2b:
                pc = ins.target;
                break;
            case 0x2c: {
                const auto cond = pop();
                if (!linked_list_truthy(cond)) pc = ins.target;
                break;
            }
            case 0x2d: {
                const auto cond = pop();
                if (linked_list_truthy(cond)) pc = ins.target;
                break;
            }
            case 0x2e: case 0x33: {
                const auto right = pop();
                const auto left = pop();
                const bool eq = left.bits == right.bits;
                if ((ins.op == 0x2e) == eq) pc = ins.target;
                break;
            }
            case 0x2f: {
                const auto right = interp::signed_bits(take(W::Number).bits);
                const auto left = interp::signed_bits(take(W::Number).bits);
                if (left >= right) pc = ins.target;
                break;
            }
            case 0x31: {
                const auto right = interp::signed_bits(take(W::Number).bits);
                const auto left = interp::signed_bits(take(W::Number).bits);
                if (left <= right) pc = ins.target;
                break;
            }
            case 0x4a: {
                // ldind.i4 in Int32::Equals
                const auto addr = take(W::ItemAddr);
                push({W::Number, addr.bits});
                break;
            }
            case 0x58: case 0x59: {
                const auto right = take(W::Number).bits;
                const auto left = take(W::Number).bits;
                push({W::Number, ins.op == 0x58 ? left + right : left - right});
                break;
            }
            case 0x69: {
                // conv.i4 after ldlen
                push(take(W::Number));
                break;
            }
            case 0x72: {
                const auto& lits = (body.image == graph.collections_image)
                                       ? graph.collections_literals : graph.core_literals;
                push({W::String, strings_.symbol(lits.at(ins.operand))});
                break;
            }
            case 0x7a: {
                const auto ex = take(W::Exception);
                if (!ex.bits || sp) site.error(3, "invalid LinkedList throw");
                const auto reason = exception_types_.at(ex.bits - 1).reason;
#ifdef NOVACLR_BCL_AUDIT
                emit_fault(ins);
#endif
                throw Raised{{6, method.token, ins.il, reason, body.image}, ex.bits};
            }
            case 0x7b: {
                const auto owner = pop();
                push(read_field(field_slot, owner, ins));
                break;
            }
            case 0x7c: {
                // ldflda _current in Enumerator::.ctor
                (void)take(W::EnumAddr);
                if (field_slot != F::EnumCurrent) site.error(3, "invalid LinkedList ldflda");
                push({W::ItemAddr, 0});
                break;
            }
            case 0x7d: {
                const auto val = pop();
                const auto owner = pop();
                write_field(field_slot, owner, val, ins);
                break;
            }
            case 0x7e: {
                if (field_slot == F::ColSrUsingKeys || field_slot == F::CoreSrUsingKeys) {
                    push({W::Number, 0});
                } else if (field_slot == F::ColSrManager) {
                    push({W::ResMgr, rt.sr_manager});
                } else if (field_slot == F::CoreEqDefaultField) {
                    push({W::Comparer, 1});
                } else {
                    site.error(3, "invalid LinkedList ldsfld");
                }
                break;
            }
            case 0x80: {
                if (field_slot != F::ColSrManager) site.error(3, "invalid LinkedList stsfld");
                rt.sr_manager = take(W::ResMgr).bits;
                break;
            }
            case 0x8c: {
                // box !0 (in Find/FindLast/GenericEqualityComparer) or box System.Int32 / box !!0
                const auto w = pop();
                if (w.role == W::Number) push({W::BoxedInt, w.bits});
                else if (w.role == W::String) push(w); // reference type box is identity (null stays null)
                else site.error(3, "invalid LinkedList box operand");
                break;
            }
            case 0x8e: {
                // ldlen in CopyTo
                const auto arr = take(W::Array);
                if (!arr.bits) {
#ifdef NOVACLR_BCL_AUDIT
                    emit_fault(ins);
#endif
                    Location{method.token, ins.il, body.image}.error(6, "System.NullReferenceException");
                }
                const auto len = is_str ? strings_.array_length(arr.bits) : storage_.length(arr.bits);
                push({W::Number, static_cast<uint32_t>(len)});
                break;
            }
            case 0xa4: {
                // stelem !0 in CopyTo
                const auto val = take(item_role);
                const auto idx = interp::signed_bits(take(W::Number).bits);
                const auto arr = take(W::Array);
                if (!arr.bits) site.error(6, "System.NullReferenceException");
                if (is_str) strings_.set_element(arr.bits, idx, val.bits);
                else storage_.set_element(arr.bits, idx, interp::signed_bits(val.bits));
                break;
            }
            case 0xd0: {
                // ldtoken FxResources.System.Collections.SR
                push({W::TypeToken, graph.fx_sr_type});
                break;
            }
            case 0xdc: {
                // endfinally in ListCtorEnumerable
                if (!in_finally) site.error(3, "unexpected LinkedList endfinally");
                in_finally = false;
                pc = leave_target;
                break;
            }
            case 0xde: {
                // leave.s
                sp = 0;
                if (target == G::ListCtorEnumerable && !in_finally &&
                    cur_pc >= body.fn.handlers[0].begin && cur_pc < body.fn.handlers[0].end) {
                    in_finally = true;
                    leave_target = ins.target;
                    pc = body.fn.handlers[0].handler;
                } else {
                    pc = ins.target;
                }
                break;
            }
            case 0xfe01: {
                const auto right = take(W::Number).bits;
                const auto left = take(W::Number).bits;
                push({W::Number, static_cast<uint32_t>(left == right)});
                break;
            }
            case 0xfe03: {
                const auto right = pop();
                const auto left = pop();
                push({W::Number, static_cast<uint32_t>(left.bits > right.bits)});
                break;
            }
            case 0xfe04: {
                const auto right = interp::signed_bits(take(W::Number).bits);
                const auto left = interp::signed_bits(take(W::Number).bits);
                push({W::Number, static_cast<uint32_t>(left < right)});
                break;
            }
            case 0xfe15: {
                // initobj !0 on Enumerator._current
                (void)take(W::ItemAddr);
                rt.cursor.high = 0;
                break;
            }
            default:
                site.error(3, "unexpected LinkedList IL opcode");
            }
        }
        site.error(3, "unterminated LinkedList method");
    }

    void linked_list_call(Frame& frame, const Instruction& ins, const Call& bound, Location site) {
        using G = LinkedLinkedList;
        using W = LinkedListWord;
        const auto* info = plan_.dependencies
            ? plan_.dependencies->linked_list(*plan_.image, bound.method, ins.constraint) : nullptr;
        if (!info || !info->graph || info->call.id != bound.id || info->call.owner != bound.owner ||
            info->call.signature.parameters.size() != bound.signature.parameters.size() ||
            (ins.constraint != 0) != info->constrained)
            site.error(3, "invalid LinkedList call binding");

        const auto& graph = *info->graph;
        const auto entry = info->entry;
        const bool is_str = graph.element == 14u;
        const W::Role item_role = is_str ? W::String : W::Number;
        const size_t pcount = bound.signature.parameters.size();

        if (frames_.size() >= depth_) site.error(7, "LinkedList call depth");

        Value temp_cursor{0, Kind::LinkedListEnumerator};
        temp_cursor.sql_present = is_str;
        Value* active_cursor = &temp_cursor;

        LinkedListArgs args{};
        uint32_t allocated = 0;

        if (ins.op == 0x73) {
            if (!info->construct || frame.stack.size() < pcount) site.error(3, "invalid LinkedList newobj");
            std::vector<Value> popped(pcount);
            for (size_t i = pcount; i > 0; --i) popped[i - 1] = frame.pop();
            if (entry == G::ListCtor || entry == G::ListCtorEnumerable) {
                allocated = LinkedListStorage::allocate_list(storage_, graph.element);
                args[0] = {W::List, allocated};
                if (entry == G::ListCtorEnumerable) {
                    args[1] = {W::Enumerable, popped[0].bits, popped[0].kind};
                }
            } else if (entry == G::NodeCtorValue) {
                allocated = LinkedListStorage::allocate_node(storage_, graph.element);
                args[0] = {W::Node, allocated};
                args[1] = {item_role, popped[0].bits};
            } else {
                site.error(3, "unsupported LinkedList constructor");
            }
        } else {
            if (frame.stack.size() <= pcount) site.error(3, "invalid LinkedList call stack");
            std::vector<Value> popped(pcount);
            for (size_t i = pcount; i > 0; --i) popped[i - 1] = frame.pop();
            const auto receiver = frame.pop();

            if (G::is_enumerator_entry(entry)) {
                if (receiver.kind != Kind::LinkedListEnumeratorAddress)
                    site.error(3, "invalid LinkedList.Enumerator receiver");
                active_cursor = &slot(receiver, site);
                if (active_cursor->kind != Kind::LinkedListEnumerator)
                    site.error(3, "invalid LinkedList.Enumerator slot");
                args[0] = {W::EnumAddr, 0};
            } else {
                if (ins.op == 0x6f) site.nonnull(receiver);
                if (bound.owner.kind == Kind::LinkedList) {
                    if (receiver.bits && receiver.kind != Kind::LinkedList)
                        site.error(3, "invalid LinkedList receiver");
                    args[0] = {W::List, receiver.bits};
                } else if (bound.owner.kind == Kind::LinkedListNode) {
                    if (receiver.bits && receiver.kind != Kind::LinkedListNode)
                        site.error(3, "invalid LinkedListNode receiver");
                    args[0] = {W::Node, receiver.bits};
                } else {
                    site.error(3, "invalid LinkedList owner kind");
                }
            }

            for (size_t i = 0; i < pcount; ++i) {
                const auto expected = bound.signature.parameters[i];
                const auto& actual = popped[i];
                if (expected.kind == Kind::LinkedListNode) {
                    if (actual.bits && actual.kind != Kind::LinkedListNode)
                        site.error(3, "invalid LinkedListNode argument");
                    args[i + 1] = {W::Node, actual.bits};
                } else if (expected.kind == Kind::Array || expected.kind == Kind::StringArray) {
                    if (actual.bits && actual.kind != expected.kind)
                        site.error(3, "invalid LinkedList array argument");
                    args[i + 1] = {W::Array, actual.bits};
                } else if (expected.kind == Kind::String) {
                    if (actual.bits && actual.kind != Kind::String)
                        site.error(3, "invalid LinkedList string argument");
                    args[i + 1] = {W::String, actual.bits};
                } else {
                    args[i + 1] = {W::Number, actual.bits};
                }
            }
        }

        LinkedListRuntime rt{*active_cursor, 0, {}};
#ifdef NOVACLR_BCL_AUDIT
        const auto& method = *graph.bodies[entry].fn.method;
        Instruction physical{};
        physical.il = ins.il;
        physical.operand = bound.method;
        linked_event(frame, physical, *graph.collections_image, method, "enter");
        const auto leave = [&](bool failure) {
            linked_event(frame, physical, *graph.collections_image, method, failure ? "unwind" : "return");
            priority_trace(method.type.c_str(), method.name.c_str(), frame.function->method->token,
                           ins.il, failure ? 0x20001u : 0x20000u, method.token);
        };
        try {
#endif
            const auto result = linked_list_body(graph, entry, args, rt,
                                                 depth_ - static_cast<uint32_t>(frames_.size()), site);
            if (ins.op == 0x73) {
                const auto k = (entry == G::NodeCtorValue) ? Kind::LinkedListNode : Kind::LinkedList;
                frame.stack.push_back({allocated, k});
            } else if (bound.signature.result.kind != Kind::Void) {
                if (result.role == W::List) frame.stack.push_back({result.bits, Kind::LinkedList});
                else if (result.role == W::Node) frame.stack.push_back({result.bits, Kind::LinkedListNode});
                else if (result.role == W::EnumVal) frame.stack.push_back(temp_cursor);
                else if (result.role == W::String) frame.stack.push_back({result.bits, Kind::String});
                else if (result.role == W::Number) frame.stack.push_back({result.bits, Kind::I32});
                else site.error(3, "invalid LinkedList return role");
            }
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif
    }
