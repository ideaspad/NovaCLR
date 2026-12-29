    // A byref into an entry is a one-based slot in this call's dictionary.
    // Zero denotes the null reference. The only consumers are checked IL
    // reads and the closed Unsafe null test. No native address is exposed.
    struct LookupWord {
        enum Role { Empty, Number, Wide, Dictionary, View, ValueRef, EntryRef, BucketRef, Buckets,
                    Entries, Comparer, Box, TypeHandle, HandleRef, RuntimeType, NumberRef, OutRef,
                    String, Exception, Pointer, LocalRef, Native, Self };
        Role role = Empty;
        uint64_t bits = 0;
        uint32_t low() const { return static_cast<uint32_t>(bits); }
    };
    using LookupArgs = std::array<LookupWord, 3>;

    LookupWord lookup_service(const DictionaryLookup& graph, DictionaryLookup::Target from,
                              DictionaryLookup::Target target, const LookupArgs& args, Location site) {
        using G = DictionaryLookup;
        using W = LookupWord;
        const auto first = args[0];
        switch (target) {
        case G::AsRef:
            if (first.role != W::Pointer || first.bits || (from != G::NullEntry && from != G::NullValue))
                site.error(3, "invalid dictionary null reference");
            return {from == G::NullEntry ? W::EntryRef : W::ValueRef};
        case G::AsPointer:
            if (from != G::IsNull || first.role != W::ValueRef)
                site.error(3, "invalid dictionary address test");
            return {W::Pointer, first.bits};
        case G::Resource:
            if (first.role != W::String) site.error(3, "invalid dictionary error resource");
            return {W::String, linked_resource_id(*graph.module, graph.module->image, first.low(), site)};
        case G::Format:
            if (first.role != W::String || args[1].role != W::Box)
                site.error(3, "invalid dictionary key format");
            return {W::String, strings_.create(linked_format(strings_.text(first.low()), 8, args[1].bits, &decimals_))};
        case G::NewKey: case G::NewInvalid: {
            if (first.role != W::String) site.error(3, "invalid dictionary exception message");
            const auto id = exception_id(graph.bodies[target].fn.method->type.c_str(), site);
            auto& error = exception_types_.at(id - 1);
            error.arity = 1;
            error.message = first.low();
            return {W::Exception, id};
        }
        default: site.error(3, "unsupported dictionary lookup service");
        }
    }

    LookupWord lookup_body(const DictionaryLookup& graph, DictionaryLookup::Target target, MapState& state,
                           const LookupArgs& args, const Value& output, uint32_t depth, Location site) {
        using G = DictionaryLookup;
        using W = LookupWord;
        if (!depth) site.error(7, "dictionary lookup call depth");
        if (target == G::DefaultComparer || target == G::Equal) {
            PairInputs inputs{};
            if (target == G::Equal) {
                if (args[0].role != W::Comparer || !args[0].bits || args[1].role != W::Number ||
                    args[2].role != W::Number) site.error(3, "invalid dictionary key comparison");
                inputs[0] = {PairWord::Comparer, args[0].low()};
                inputs[1] = {PairWord::Number, args[1].low()};
                inputs[2] = {PairWord::Number, args[2].low()};
            }
            const auto child = target == G::Equal ? PairCollection::Equals : PairCollection::DefaultComparer;
            const auto result = pair_body(graph.equality, child, state, {}, inputs, depth, site);
            return {target == G::Equal ? W::Number : W::Comparer, result.bits};
        }
        const auto& body = graph.bodies[target];
        W stack[4]{};
        W constructed;
        std::array<W, 11> locals{};
        size_t size = 0;
        const auto push = [&](W word) {
            if (size == 4 || word.role == W::Empty) site.error(3, "invalid dictionary lookup push");
            stack[size++] = word;
        };
        const auto pop = [&]() {
            if (!size) site.error(3, "invalid dictionary lookup pop");
            return stack[--size];
        };
        const auto take = [&](W::Role role) {
            const auto word = pop();
            if (word.role != role) site.error(3, "invalid dictionary lookup operand");
            return word;
        };
        const auto entry = [&](uint32_t address) {
            if (!address || address > state.entries.size() || !state.entries[address - 1].live)
                site.error(3, "invalid dictionary entry address");
            return address - 1;
        };
        for (size_t pc = 0; pc < body.fn.code.size();) {
            if (!remaining_) site.error(7, "dictionary lookup instruction budget");
            --remaining_;
            const auto field = body.fields[pc];
            const auto& ins = body.fn.code[pc++];
            switch (ins.op) {
            case 2: case 3: case 4: push(args.at(ins.operand)); break;
            case 6: case 7: case 8: case 9: case 0x11: push(locals.at(ins.operand)); break;
            case 10: case 11: case 12: case 13: case 0x13: locals.at(ins.operand) = pop(); break;
            case 0x0f: {
                const auto argument = args.at(ins.operand);
                if (argument.role != (target == G::FromHandle ? W::TypeHandle : W::Number))
                    site.error(3, "invalid dictionary argument address");
                push({target == G::FromHandle ? W::HandleRef : W::NumberRef, argument.bits});
                break;
            }
            case 0x12:
                if (target == G::ValueTypeImpl) push(locals.at(ins.operand));
                else push({W::LocalRef, ins.operand});
                break;
            case 0x16: case 0x17: case 0x18: case 0x1a: case 0x1f: case 0x20:
                push({W::Number, ins.operand});
                break;
            case 0x28: case 0x6f: case 0x73: {
                const auto child = body.calls.at(pc - 1);
                if (child >= G::Size || !graph.bodies[child].fn.method)
                    site.error(3, "unbound dictionary lookup call");
                const auto& method = *graph.bodies[child].fn.method;
                const auto count = method.parameter_count + (ins.op != 0x73 && (method.flags & 0x10u) == 0);
                const bool construct = child == G::NativeCtor;
                LookupArgs inputs{};
                if (count > size || count + construct > inputs.size())
                    site.error(3, "invalid dictionary lookup argument count");
                for (size_t i = count; i > 0; --i) inputs[i - 1 + construct] = pop();
                if (construct) inputs[0] = {W::Self};
                if (ins.op == 0x6f && !ins.constraint && !inputs[0].bits)
                    site.error(6, "System.NullReferenceException");
                const bool service = child >= G::AsRef;
                if (!service && depth <= 1) site.error(7, "dictionary lookup nested call depth");
#ifdef NOVACLR_BCL_AUDIT
                const auto& parent = *body.fn.method;
                const auto* digest = graph.module->image.sha256.data();
                const auto event = [&](const char* action) {
                    priority_linked(digest, parent.token, ins.il, ins.operand, digest, method.token,
                                    method.type.c_str(), method.name.c_str(), action);
                };
                trace_site(graph.module->image, parent, ins.il, ins.op, ins.operand);
                event(service ? "service" : "enter");
#endif
                if (service) {
                    push(lookup_service(graph, target, child, inputs, site));
                    break;
                }
#ifdef NOVACLR_BCL_AUDIT
                try {
#endif
                    const auto result = lookup_body(graph, child, state, inputs, output, depth - 1, site);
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
            case 0x2a: {
                if (target == G::NativeCtor || target == G::KeepAlive) {
                    const bool ctor = target == G::NativeCtor;
                    if (size || (ctor ? constructed.role != W::Native : args[0].role != W::RuntimeType))
                        site.error(3, "invalid dictionary type handle");
                    return constructed;
                }
                const auto role = target == G::GetNative || target == G::AsTable ? W::Native :
                                  target == G::Find || target == G::NullValue ? W::ValueRef :
                                  target == G::NullEntry ? W::EntryRef : target == G::Bucket ? W::BucketRef :
                                  target == G::FromHandle ? W::RuntimeType : target == G::MissingError ? W::Exception :
                                  target == G::MissingText || target == G::ConcurrentText ? W::String : W::Number;
                if (size != 1 || stack[0].role != role) site.error(3, "invalid dictionary lookup result");
                return pop();
            }
            case 0x2b: pc = ins.target; break;
            case 0x2c: case 0x2d: case 0x39: case 0x3a: {
                const auto condition = pop();
                if (condition.role != W::Box && condition.role != W::Number &&
                    condition.role != W::Comparer && condition.role != W::Buckets)
                    site.error(3, "invalid dictionary lookup branch");
                const bool truth = condition.role == W::Box || condition.bits != 0;
                if (truth == (ins.op == 0x2d || ins.op == 0x3a)) pc = ins.target;
                break;
            }
            case 0x33: case 0x34: case 0x36: case 0x41: {
                const auto right = take(W::Number).low();
                const auto left = take(W::Number).low();
                if (ins.op == 0x33 ? left != right : ins.op == 0x36 ? left <= right : left >= right)
                    pc = ins.target;
                break;
            }
            case 0x4a: {
                const auto ref = pop();
                if (ref.role == W::BucketRef) push({W::Number, state.buckets.at(ref.low())});
                else if (ref.role == W::NumberRef) push({W::Number, ref.low()});
                else site.error(3, "invalid dictionary integer address");
                break;
            }
            case 0x58: case 0x59: case 0x5a: {
                const auto right = pop();
                const auto left = take(right.role);
                if (left.role == W::Number && ins.op != 0x5a)
                    push({W::Number, ins.op == 0x58 ? left.low() + right.low() : left.low() - right.low()});
                else if (left.role == W::Wide && ins.op != 0x59)
                    push({W::Wide, ins.op == 0x58 ? left.bits + right.bits : left.bits * right.bits});
                else site.error(3, "invalid dictionary arithmetic operands");
                break;
            }
            case 0x5f: case 0xfe03: {
                const auto right = take(W::Number).low();
                const auto left = pop();
                if (left.role != W::Number && (left.role != W::Native || ins.op != 0x5f))
                    site.error(3, "invalid dictionary type mask");
                push({W::Number, ins.op == 0x5f ? left.low() & right : static_cast<uint32_t>(left.low() > right)});
                break;
            }
            case 0x64: {
                const auto shift = take(W::Number).low() & 63u;
                push({W::Wide, take(W::Wide).bits >> shift});
                break;
            }
            case 0x69: case 0xd3: push(take(W::Number)); break;
            case 0x6a: case 0x6e: push({W::Wide, take(W::Number).low()}); break;
            case 0x6d: push({W::Number, take(W::Wide).low()}); break;
            case 0x71: {
                const auto index = entry(take(W::ValueRef).low());
                push({W::Number, static_cast<uint32_t>(state.entries[index].value)});
                break;
            }
            case 0x72: push({W::String, strings_.symbol(body.literal)}); break;
            case 0x7a: {
                const auto id = take(W::Exception).low();
                if (!id || size) site.error(3, "invalid dictionary exception");
                const auto& method = *body.fn.method;
#ifdef NOVACLR_BCL_AUDIT
                const auto* digest = graph.module->image.sha256.data();
                priority_linked(digest, method.token, ins.il, 0, digest, method.token,
                                method.type.c_str(), method.name.c_str(), "throw");
#endif
                throw Raised{{6, method.token, ins.il, exception_types_.at(id - 1).reason, &graph.module->image}, id};
            }
            case 0x7b: case 0x7c:
                if (field == G::Dictionary) {
                    const auto view = take(W::View).low();
                    if (!view || view > maps_.size() || maps_[view - 1].family != (target == G::KeyContains ? map_hash + 3 : map_wrapper) ||
                        maps_[view - 1].root != state.root) site.error(3, "invalid dictionary view");
                    push({W::Dictionary, state.root});
                } else if (field == G::RuntimeClass) {
                    push({W::RuntimeType, take(W::HandleRef).low()});
                } else if (field == G::Native) {
                    const auto token = take(W::RuntimeType).low();
                    if (token != graph.integer) site.error(3, "invalid dictionary runtime type");
                    // Keep the TypeHandle tag bits clear for this TypeDef.
                    // As in span transfer, only the verified MethodTable
                    // category bits are projected, never a VM pointer.
                    push({W::Native, token << 2});
                } else if (field == G::Address || field == G::Flags) {
                    const auto handle = take(W::Native);
                    if (handle.bits != (graph.integer << 2)) site.error(3, "invalid dictionary type handle");
                    if (field == G::Address) push(handle);
                    else {
                        const auto& type = graph.module->classes.at(graph.integer);
                        push({W::Number, type.base == graph.value_type ? G::value_category : 0u});
                    }
                } else if (field >= G::EntryHash && field <= G::EntryValue) {
                    const auto index = entry(take(W::EntryRef).low());
                    if (field == G::EntryHash) push({W::Number, state.links[index].hash});
                    if (field == G::EntryKey) push({W::Number, static_cast<uint32_t>(state.entries[index].key)});
                    if (field == G::EntryNext) push({W::Number, state.links[index].next});
                    if (field == G::EntryValue) push({W::ValueRef, index + 1});
                } else {
                    if (take(W::Dictionary).bits != state.root) site.error(3, "invalid dictionary storage");
                    if (field == G::Buckets || field == G::Entries)
                        push({field == G::Buckets ? W::Buckets : W::Entries, state.capacity ? state.root : 0u});
                    // The only admitted Int32 comparer is the default one.
                    // Its Dictionary field is null on the value-type path.
                    else if (field == G::Comparer) push({W::Comparer});
                    else if (field == G::Multiplier) push({W::Wide, state.multiplier});
                    else site.error(3, "invalid dictionary lookup field");
                }
                break;
            case 0x7d:
                if (field != G::Address) site.error(3, "invalid dictionary type handle assignment");
                constructed = take(W::Native);
                take(W::Self);
                break;
            case 0x81: {
                const auto value = take(W::Number).low();
                take(W::OutRef);
                write(output, {value}, site);
                break;
            }
            case 0x8c: push({W::Box, take(W::Number).low()}); break;
            case 0x8e: case 0x8f: {
                const auto index = ins.op == 0x8f ? take(W::Number).low() : 0u;
                const auto array = pop();
                if (array.bits != state.root || (array.role != W::Buckets && array.role != W::Entries))
                    site.error(3, "invalid dictionary lookup array");
                if (ins.op == 0x8e) push({W::Number, state.capacity});
                else if (index >= state.capacity) site.error(6, "System.IndexOutOfRangeException");
                else if (array.role == W::Buckets) push({W::BucketRef, index});
                else push({W::EntryRef, index + 1});
                break;
            }
            case 0xd0:
                if (target != G::Find) site.error(3, "unexpected dictionary descriptor");
                push({W::TypeHandle, graph.integer});
                break;
            case 0xe0:
                if (take(W::Number).bits) site.error(3, "nonzero dictionary null test");
                push({W::Pointer});
                break;
            case 0xfe01: {
                const auto right = pop();
                if (right.role != W::Number && right.role != W::Pointer)
                    site.error(3, "invalid dictionary comparison");
                push({W::Number, take(right.role).bits == right.bits});
                break;
            }
            case 0xfe15: {
                const auto address = pop();
                if (address.role == W::OutRef) write(output, {0}, site);
                else if (address.role == W::LocalRef) locals.at(address.low()) = {W::Number};
                else site.error(3, "invalid dictionary default value address");
                break;
            }
            default: site.error(3, "unexpected dictionary lookup instruction");
            }
        }
        site.error(3, "missing dictionary lookup return");
    }

    PairWord pair_query(PairCollection::Target target, MapState& state, const PairInputs& inputs,
                        uint32_t depth, Location site) {
        using G = DictionaryLookup;
        using W = LookupWord;
        const auto* graph = plan_.dependencies->dictionary_lookup();
        const bool find = target == PairCollection::Find;
        if (!graph || state.buckets.size() != state.capacity || state.links.size() != state.entries.size())
            site.error(3, "invalid dictionary lookup projection");
        LookupArgs args{};
        if (find) {
            if (inputs[0].role != PairWord::Receiver || inputs[0].bits != state.root ||
                inputs[1].role != PairWord::Number) site.error(3, "invalid dictionary pair lookup");
            args[0] = {W::Dictionary, state.root};
            args[1] = {W::Number, inputs[1].bits};
        } else {
            if (target != PairCollection::IsNull || inputs[0].role != PairWord::EntryAddress)
                site.error(3, "invalid dictionary pair address");
            args[0] = {W::ValueRef, inputs[0].bits};
        }
        const auto result = lookup_body(*graph, find ? G::Find : G::IsNull, state, args, {}, depth, site);
        return {find ? PairWord::EntryAddress : PairWord::Number, result.low()};
    }

    bool dictionary_lookup_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                                const DictionaryLookup& graph, DictionaryLookup::Target target) {
        using G = DictionaryLookup;
        using W = LookupWord;
        const bool keys = target == G::KeyContains;
        const bool wrapper = target == G::ReadOnlyContains || target == G::ReadOnlyItem ||
                             target == G::ReadOnlyTryGet;
        const bool result_address = target == G::TryGet || target == G::ReadOnlyTryGet;
        const auto count = bound.signature.parameters.size();
        if (!bound.signature.instance || count != (result_address ? 2u : 1u) || frame.stack.size() <= count ||
            (ins.op != 0x28 && ins.op != 0x6f) || ins.constraint || bound.method != ins.operand)
            site.error(3, "invalid dictionary lookup call");
        const auto base = frame.stack.size() - count - 1;
        const auto receiver = frame.stack[base];
        if (ins.op == 0x6f) site.nonnull(receiver);
        if (!receiver.bits) site.error(6, "System.NullReferenceException");
        if (receiver.kind != Kind::IntMap || receiver.bits > maps_.size() ||
            frame.stack[base + 1].kind != Kind::I32) site.error(3, "invalid dictionary lookup operands");
        const auto& handle = maps_[receiver.bits - 1];
        if (wrapper) {
            if (handle.family != map_wrapper || !handle.root || handle.root > maps_.size())
                site.error(3, "invalid read-only dictionary backing handle");
            // A sorted or ordered dictionary has a different virtual target.
            // Resolve this before the first managed event or any byref write.
            if (maps_[handle.root - 1].family != map_hash) return false;
        }
        auto& state = cursor_map(keys || wrapper ? handle.root : receiver.bits, site);
        if (state.buckets.size() != state.capacity || state.links.size() != state.entries.size())
            site.error(3, "invalid dictionary lookup storage");
        if (frames_.size() >= depth_) site.error(7, "dictionary lookup call depth");
        // Copy the key before writing the byref. The caller can use the same
        // argument or local for both, including on a failed lookup.
        const auto output = result_address ? frame.stack.back() : Value{};
        LookupArgs args{};
        args[0] = {keys || wrapper ? W::View : W::Dictionary, receiver.bits};
        args[1] = {W::Number, frame.stack[base + 1].bits};
        if (result_address) args[2] = {W::OutRef};
#ifdef NOVACLR_BCL_AUDIT
        const auto& method = *graph.bodies[target].fn.method;
        linked_event(frame, ins, graph.module->image, method, "enter");
        const auto leave = [&](bool failure) {
            linked_event(frame, ins, graph.module->image, method, failure ? "unwind" : "return");
            priority_trace(method.type.c_str(), method.name.c_str(), frame.function->method->token,
                           ins.il, failure ? 0x20001u : 0x20000u, method.token);
        };
        try {
#endif
            const auto result = lookup_body(graph, target, state, args, output,
                                            depth_ - static_cast<uint32_t>(frames_.size()), site);
            frame.stack.resize(base);
            frame.stack.push_back({result.low()});
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif
        return true;
    }
