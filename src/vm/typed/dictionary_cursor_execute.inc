    // This projection borrows only a frame slot and a dictionary handle.
    // Entry addresses in IL are bounds-checked indices into the same store,
    // never pointers into a vector that a later insertion could reallocate.
    struct DictionaryWord {
        enum Role { Empty, Number, Dictionary, CursorAddress, CursorValue, ItemAddress, PairAddress,
                    Pair, Array, EntryAddress, String, Exception, View, ViewAddress };
        Role role = Empty;
        uint32_t bits = 0;
        uint32_t high = 0;
    };
    using DictionaryArgs = std::array<DictionaryWord, 3>;

    MapState& cursor_map(uint32_t handle, Location site) {
        if (!handle) site.error(6, "System.NullReferenceException");
        if (handle > maps_.size()) site.error(3, "invalid dictionary cursor handle");
        auto& state = maps_[handle - 1];
        if (state.family != map_hash || state.root != handle) site.error(5, "invalid dictionary cursor storage");
        if (state.entries.size() != state.positions.size() + state.free.size() ||
            state.entries.size() > state.capacity) site.error(3, "invalid dictionary cursor slots");
        return state;
    }

    DictionaryWord dictionary_cursor_body(const DictionaryCursor& graph, DictionaryCursor::Target target,
                                          const DictionaryArgs& args, Value& cursor, uint32_t depth, Location site) {
        using G = DictionaryCursor;
        using W = DictionaryWord;
        if (!depth) site.error(7, "dictionary cursor call depth");
        const auto& body = graph.bodies[target];
        W stack[4]{}, locals[2]{};
        W pair{W::Pair};
        W view{W::View};
        const bool scalar = graph.projection != G::Pairs;
        auto& component = graph.projection == G::Keys ? cursor.count : cursor.field;
        size_t size = 0;
        const auto push = [&](W word) {
            if (size == 4 || word.role == W::Empty) site.error(3, "invalid dictionary cursor push");
            stack[size++] = word;
        };
        const auto pop = [&]() {
            if (!size) site.error(3, "invalid dictionary cursor pop");
            return stack[--size];
        };
        const auto take = [&](W::Role role) {
            const auto word = pop();
            if (word.role != role) site.error(3, "invalid dictionary cursor operand");
            return word.bits;
        };
        const auto entry = [&](uint32_t index) -> const MapEntry& {
            const auto& state = cursor_map(cursor.bits, site);
            if (index >= state.entries.size()) site.error(6, "System.IndexOutOfRangeException");
            return state.entries[index];
        };
#ifdef NOVACLR_BCL_AUDIT
        const auto fault = [&](const Instruction& ins) {
            const auto& method = *body.fn.method;
            const auto* digest = graph.image->sha256.data();
            priority_linked(digest, method.token, ins.il, 0, digest, method.token,
                            method.type.c_str(), method.name.c_str(), "throw");
        };
#endif
        for (size_t pc = 0; pc < body.fn.code.size();) {
            if (!remaining_) site.error(7, "dictionary cursor instruction budget");
            --remaining_;
            const auto field = body.fields[pc];
            const auto& ins = body.fn.code[pc++];
            switch (ins.op) {
            case 2: case 3: case 4: push(args.at(ins.operand)); break;
            case 6: case 7: push(locals[ins.operand]); break;
            case 0x0a: {
                const auto role = target == G::ViewGetter ? W::View : W::EntryAddress;
                locals[0] = {role, take(role)};
                break;
            }
            case 0x0b: locals[1] = {W::Number, take(W::Number)}; break;
            case 0x15: case 0x16: case 0x17: case 0x18: push({W::Number, ins.operand}); break;
            case 0x25: {
                const auto word = pop();
                push(word);
                push(word);
                break;
            }
            case 0x26: take(W::View); break;
            case 0x2a: {
                if (target == G::Construct || target == G::MakePair || target == G::Dispose ||
                    target == G::ViewCtor || target == G::ObjectCtor) {
                    if (size) site.error(3, "unexpected dictionary cursor return");
                    if (target == G::Construct) return {W::CursorValue};
                    if (target == G::MakePair) return pair;
                    if (target == G::ViewCtor) {
                        if (!view.bits) site.error(3, "uninitialized dictionary collection");
                        return view;
                    }
                    return {};
                }
                const auto role = target == G::VersionText || target == G::ArgumentName ? W::String :
                                  target == G::ViewGetter ? W::View : target == G::Create ? W::CursorValue :
                                  target == G::Current && !scalar ? W::Pair : W::Number;
                if (size != 1 || stack[0].role != role) site.error(3, "invalid dictionary cursor result");
                return pop();
            }
            case 0x2b: case 0x38: pc = ins.target; break;
            case 0x2d:
                if (take(target == G::ViewGetter ? W::View : W::Dictionary)) pc = ins.target;
                break;
            case 0x2e: case 0x37: {
                const auto right = take(W::Number);
                const auto left = take(W::Number);
                if (ins.op == 0x2e ? left == right : left < right) pc = ins.target;
                break;
            }
            case 0x32: {
                const auto right = interp::signed_bits(take(W::Number));
                const auto left = interp::signed_bits(take(W::Number));
                if (left < right) pc = ins.target;
                break;
            }
            case 0x45: {
                const auto index = take(W::Number);
                if (index < ins.targets.size()) pc = ins.targets[index];
                break;
            }
            case 0x58: case 0x59: {
                const auto right = take(W::Number);
                const auto left = take(W::Number);
                push({W::Number, ins.op == 0x58 ? left + right : left - right});
                break;
            }
            case 0x72:
                push({W::String, strings_.symbol(graph.literals.at(ins.operand))});
                break;
            case 0x28: case 0x6f: case 0x73: {
                const auto child = body.calls.at(pc - 1);
                if (child >= G::Size || !graph.bodies[child].fn.method)
                    site.error(3, "unbound dictionary cursor call");
                const auto& method = *graph.bodies[child].fn.method;
                const bool service = child >= G::LoadResource;
                if (!service && depth <= 1) site.error(7, "dictionary cursor nested call depth");
                DictionaryArgs inputs{};
                if (child == G::ViewCtor || child == G::Construct || child == G::MakePair) {
                    const auto address = child == G::Construct ? W::CursorAddress :
                                         child == G::ViewCtor ? W::ViewAddress : W::PairAddress;
                    inputs[0] = {address};
                    if (method.parameter_count == 2) inputs[2] = {W::Number, take(W::Number)};
                    const auto first = child == G::MakePair ? W::Number : W::Dictionary;
                    inputs[1] = {first, take(first)};
                } else if (child == G::MapCount) {
                    inputs[0] = {W::Dictionary, take(W::Dictionary)};
                    if (!inputs[0].bits) site.error(6, "System.NullReferenceException");
                } else if (child == G::ObjectCtor) inputs[0] = {W::ViewAddress, take(W::ViewAddress)};
                else if (child == G::NullError || child == G::ArgumentName) inputs[0] = {W::Number, take(W::Number)};
                else if (service) inputs[0] = {W::String, take(W::String)};
                else if (size) site.error(3, "invalid version failure operands");
#ifdef NOVACLR_BCL_AUDIT
                const auto& parent = *body.fn.method;
                const auto* digest = graph.image->sha256.data();
                const auto event = [&](const char* action) {
                    priority_linked(digest, parent.token, ins.il, ins.operand, digest, method.token,
                                    method.type.c_str(), method.name.c_str(), action);
                };
                priority_trace(parent.type.c_str(), parent.name.c_str(), parent.token, ins.il, ins.op, ins.operand);
                event(service ? "service" : "enter");
#endif
                // Retain the existing neutral resource loader and exception
                // store at their physical service calls in the CoreLib IL.
                if (child == G::LoadResource) {
                    push({W::String, linked_resource_id(*graph.module, *graph.image, inputs[0].bits, site)});
                    break;
                }
                if (child == G::NewNullException) {
                    Call ctor{};
                    ctor.builtin = Builtin::ExceptionCtor;
                    ctor.id = static_cast<uint32_t>(ExceptionOp::Name);
                    const auto error = exception_extra(ctor, {}, {{inputs[0].bits, Kind::String}},
                                                       site, method.type.c_str());
                    push({W::Exception, error.bits});
                    break;
                }
                if (child == G::NewException) {
                    const auto id = exception_id(method.type.c_str(), site);
                    auto& error = exception_types_.at(id - 1);
                    error.arity = 1;
                    error.message = inputs[0].bits;
                    push({W::Exception, id});
                    break;
                }
#ifdef NOVACLR_BCL_AUDIT
                try {
#endif
                    const auto result = dictionary_cursor_body(graph, child, inputs, cursor, depth - 1, site);
                    if (result.role != W::Empty) push(result);
#ifdef NOVACLR_BCL_AUDIT
                } catch (...) {
                    event("unwind");
                    throw;
                }
                event("return");
#endif
                break;
            }
            case 0x7a: {
                const auto id = take(W::Exception);
                if (!id || size) site.error(3, "invalid dictionary cursor exception");
                const auto reason = exception_types_.at(id - 1).reason;
#ifdef NOVACLR_BCL_AUDIT
                fault(ins);
#endif
                throw Raised{{6, body.fn.method->token, ins.il, reason, graph.image}, id};
            }
            case 0x7b:
                if (field == G::ViewDictionary) {
                    const auto handle = take(W::View);
                    if (!handle) site.error(6, "System.NullReferenceException");
                    if (handle > maps_.size() || maps_[handle - 1].family != graph.family())
                        site.error(3, "wrong dictionary collection type");
                    push({W::Dictionary, maps_[handle - 1].root});
                } else if (field == G::MapVersion || field == G::Count || field == G::Entries ||
                           field == G::ViewCache || field == G::FreeCount) {
                    const auto id = take(W::Dictionary);
#ifdef NOVACLR_BCL_AUDIT
                    if (!id) fault(ins);
#endif
                    const auto& state = cursor_map(id, {body.fn.method->token, ins.il, graph.image});
                    if (field == G::Entries) push({W::Array, id});
                    else if (field == G::ViewCache)
                        push({W::View, graph.projection == G::Keys ? state.keys : state.values});
                    else if (field == G::FreeCount) push({W::Number, static_cast<uint32_t>(state.free.size())});
                    else push({W::Number, field == G::MapVersion ? state.version :
                                            static_cast<uint32_t>(state.entries.size())});
                } else if (field == G::Link || field == G::EntryKey || field == G::EntryValue) {
                    const auto index = take(W::EntryAddress);
                    const auto& item = entry(index);
                    if (field == G::Link) push({W::Number, cursor_map(cursor.bits, site).links.at(index).next});
                    else {
                        if (!item.live) site.error(3, "invalid free dictionary entry");
                        push({W::Number, static_cast<uint32_t>(field == G::EntryKey ? item.key : item.value)});
                    }
                } else {
                    take(W::CursorAddress);
                    if (field == G::Dictionary) push({W::Dictionary, cursor.bits});
                    else if (field == G::Version) push({W::Number, cursor.high});
                    else if (field == G::Index) push({W::Number, cursor.index});
                    else if (field == G::Item && scalar) push({W::Number, component});
                    else if (field == G::Item) push({W::Pair, cursor.count, cursor.field});
                    else site.error(3, "invalid dictionary cursor field read");
                }
                break;
            case 0x7c:
                if (field != G::Item) site.error(3, "invalid address of dictionary cursor field");
                take(W::CursorAddress);
                push({W::ItemAddress});
                break;
            case 0x7d: {
                const auto value = pop();
                if (field == G::ViewDictionary) {
                    take(W::ViewAddress);
                    if (value.role != W::Dictionary || view.bits) site.error(3, "invalid dictionary view root");
                    // Object..ctor cannot publish the object. Materialize its
                    // handle when the validated readonly field is assigned.
                    const auto root = cursor_map(value.bits, site).root;
                    view.bits = map_owner(graph.family(), root, site);
                    break;
                }
                if (field == G::ViewCache) {
                    auto& state = cursor_map(take(W::Dictionary), site);
                    if (value.role != W::View || !value.bits || value.bits > maps_.size() ||
                        maps_[value.bits - 1].family != graph.family() || maps_[value.bits - 1].root != state.root)
                        site.error(3, "invalid dictionary view cache");
                    (graph.projection == G::Keys ? state.keys : state.values) = value.bits;
                    break;
                }
                if (field == G::PairKey || field == G::PairValue) {
                    take(W::PairAddress);
                    if (value.role != W::Number) site.error(3, "invalid dictionary pair component");
                    (field == G::PairKey ? pair.bits : pair.high) = value.bits;
                    break;
                }
                take(W::CursorAddress);
                if (field == G::Dictionary && value.role == W::Dictionary) cursor.bits = value.bits;
                else if (field == G::Version && value.role == W::Number) cursor.high = value.bits;
                else if (field == G::Index && value.role == W::Number) cursor.index = value.bits;
                // For a MapCursor value this word is the return mode. Only
                // its MapCursorAddress has a frame id, in a separate slot.
                else if (field == G::ReturnType && value.role == W::Number) cursor.frame = value.bits;
                else if (field == G::Item && scalar && value.role == W::Number) component = value.bits;
                else if (field == G::Item && !scalar && value.role == W::Pair) {
                    cursor.count = value.bits;
                    cursor.field = value.high;
                } else site.error(3, "invalid dictionary cursor field write");
                break;
            }
            case 0x8f: {
                const auto index = take(W::Number);
                if (take(W::Array) != cursor.bits) site.error(3, "wrong dictionary cursor array");
                entry(index);
                push({W::EntryAddress, index});
                break;
            }
            case 0xfe15:
                take(W::ItemAddress);
                if (scalar) component = 0;
                else cursor.count = cursor.field = 0;
                break;
            default: site.error(3, "unexpected dictionary cursor instruction");
            }
        }
        site.error(3, "unterminated dictionary cursor method");
    }

    void dictionary_cursor_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                                const DictionaryCursor& graph, DictionaryCursor::Target target) {
        using G = DictionaryCursor;
        using W = DictionaryWord;
        const bool construct = target == G::ViewCtor;
        if (!bound.signature.instance || bound.signature.parameters.size() != (construct ? 1u : 0u) ||
            frame.stack.empty() || graph.projection != G::select(bound) || (ins.constraint && target != G::Dispose) ||
            (construct ? ins.op != 0x73 : (ins.op != 0x28 && ins.op != 0x6f)))
            site.error(3, "invalid dictionary cursor call");
        const auto receiver = frame.stack.back();
        Value created{0, Kind::MapCursor};
        Value* cursor = &created;
        DictionaryArgs args{};
        if (construct) {
            if (receiver.bits && receiver.kind != Kind::IntMap)
                site.error(3, "invalid dictionary constructor argument");
            args[0] = {W::ViewAddress};
            args[1] = {W::Dictionary, receiver.bits};
        } else if (target == G::Create || target == G::ViewGetter || target == G::ViewCount) {
            if (ins.op == 0x6f) site.nonnull(receiver);
            if (receiver.kind != Kind::IntMap) site.error(3, "invalid dictionary cursor owner");
            args[0] = {bound.owner.token == map_hash ? W::Dictionary : W::View, receiver.bits};
        } else {
            if (receiver.kind != Kind::MapCursorAddress) site.error(3, "invalid dictionary cursor receiver");
            cursor = &slot(receiver, site);
            if (cursor->kind != Kind::MapCursor) site.error(3, "invalid dictionary cursor slot");
            args[0] = {W::CursorAddress};
        }
        if (frames_.size() >= depth_) site.error(7, "dictionary cursor call depth");
#ifdef NOVACLR_BCL_AUDIT
        const auto& method = *graph.bodies[target].fn.method;
        // A constrained Dispose has a plan-local call index. Report the
        // MemberRef in the source method, just like an ordinary value call.
        Instruction physical{};
        physical.il = ins.il;
        physical.operand = bound.method;
        linked_event(frame, physical, *graph.image, method, "enter");
        const auto leave = [&](bool failure) {
            linked_event(frame, physical, *graph.image, method, failure ? "unwind" : "return");
            priority_trace(method.type.c_str(), method.name.c_str(), frame.function->method->token,
                           ins.il, failure ? 0x20001u : 0x20000u, method.token);
        };
        try {
#endif
            const auto result = dictionary_cursor_body(graph, target, args, *cursor,
                                                       depth_ - static_cast<uint32_t>(frames_.size()), site);
            if (target == G::Create) frame.stack.back() = created;
            else if (result.role == W::View) frame.stack.back() = {result.bits, Kind::IntMap};
            else if (result.role == W::Number) frame.stack.back() = {result.bits};
            else if (result.role == W::Pair)
                frame.stack.back() = map_pair({interp::signed_bits(result.bits), interp::signed_bits(result.high)});
            else frame.stack.pop_back();
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif
    }
