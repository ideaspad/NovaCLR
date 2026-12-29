// Included by execute.cpp after dictionary_lookup_execute.inc.
    struct MutEntry {
        uint32_t hash = 0;
        int32_t next = 0;
        int32_t key = 0;
        int32_t value = 0;
    };

    struct MutWord {
        enum Role : uint8_t {
            Empty, Number, Wide, Double,
            Dictionary, Buckets, Entries,
            BucketRef, EntryRef, EntryValue,
            Comparer, Box,
            TypeHandle, HandleRef, RuntimeType,
            NumberRef, OutRef,
            String, Exception,
            PrimeField, PrimeSpan, PrimeSpanRef, PrimeRef,
            MethodTable, DataRef
        };
        Role role = Empty;
        uint64_t bits = 0;
        uint32_t aux = 0;
        uint32_t e_hash = 0;
        int32_t e_next = 0;
        int32_t e_key = 0;
        int32_t e_val = 0;
        uint32_t low() const { return static_cast<uint32_t>(bits); }
    };
    using MutArgs = std::array<MutWord, 4>;

    struct MutContext {
        MapState& state;
        uint32_t self_id = 0;
        uint32_t old_capacity = 0;
        int32_t count = 0;
        int32_t free_list = -1;
        int32_t free_count = 0;
        uint32_t buckets_id = 0;
        uint32_t entries_id = 0;
        std::vector<std::vector<uint32_t>> temp_buckets;
        std::vector<std::vector<MutEntry>> temp_entries;
        bool dirty_full = false;
        bool popped_free = false;
        int32_t inserted_idx = -1;
        int32_t removed_idx = -1;
        uint32_t removed_prev = UINT32_MAX;
        uint32_t removed_next = UINT32_MAX;

        uint32_t bucket_length(uint32_t id, Location site) const {
            if (id == 1) return static_cast<uint32_t>(state.buckets.size());
            if (id >= 2 && id - 2 < temp_buckets.size())
                return static_cast<uint32_t>(temp_buckets[id - 2].size());
            site.error(3, "invalid dictionary buckets handle");
        }

        uint32_t entry_length(uint32_t id, Location site) const {
            if (id == 1) return old_capacity;
            if (id >= 2 && id - 2 < temp_entries.size())
                return static_cast<uint32_t>(temp_entries[id - 2].size());
            site.error(3, "invalid dictionary entries handle");
        }

        MutEntry read_entry(uint32_t id, uint32_t index, Location site) const {
            if (id == 1) {
                if (index >= old_capacity) site.error(6, "System.IndexOutOfRangeException");
                if (index >= state.entries.size()) return {};
                return {state.links[index].hash, interp::signed_bits(state.links[index].next),
                        state.entries[index].key, state.entries[index].value};
            }
            if (id >= 2 && id - 2 < temp_entries.size()) {
                const auto& vec = temp_entries[id - 2];
                if (index >= vec.size()) site.error(6, "System.IndexOutOfRangeException");
                return vec[index];
            }
            site.error(3, "invalid dictionary entry array");
        }

        void write_entry(uint32_t id, uint32_t index, MutEntry value, Location site) {
            if (id == 1) {
                if (index >= old_capacity) site.error(6, "System.IndexOutOfRangeException");
                if (index >= state.entries.size()) site.error(3, "dictionary live entry out of count");
                state.links[index].hash = value.hash;
                state.links[index].next = static_cast<uint32_t>(value.next);
                state.entries[index].key = value.key;
                state.entries[index].value = value.value;
                return;
            }
            if (id >= 2 && id - 2 < temp_entries.size()) {
                auto& vec = temp_entries[id - 2];
                if (index >= vec.size()) site.error(6, "System.IndexOutOfRangeException");
                vec[index] = value;
                return;
            }
            site.error(3, "invalid dictionary entry write");
        }
    };

    void dictionary_mutation_commit(MutContext& ctx, Location site) {
        auto& state = ctx.state;
        if (!ctx.dirty_full) {
            if (ctx.inserted_idx >= 0) {
                const auto idx = static_cast<uint32_t>(ctx.inserted_idx);
                if (ctx.popped_free) {
                    if (state.free.empty() || state.free.back() != idx)
                        site.error(3, "dictionary free-list mismatch");
                    state.free.pop_back();
                }
                state.entries.at(idx).live = true;
                state.positions[state.entries[idx].key] = idx;
                auto& link = state.links.at(idx);
                link.previous = UINT32_MAX;
                if (link.next != UINT32_MAX) state.links.at(link.next).previous = idx;
            } else if (ctx.removed_idx >= 0) {
                const auto idx = static_cast<uint32_t>(ctx.removed_idx);
                state.positions.erase(state.entries.at(idx).key);
                state.entries[idx].live = false;
                state.free.push_back(idx);
                state.links.at(idx).previous = UINT32_MAX;
                if (ctx.removed_next != UINT32_MAX) state.links.at(ctx.removed_next).previous = ctx.removed_prev;
            }
            return;
        }
        const auto count = static_cast<uint32_t>(ctx.count);
        if (ctx.entries_id >= 2) {
            const auto& src = ctx.temp_entries.at(ctx.entries_id - 2);
            if (count > src.size()) site.error(3, "dictionary entry count exceeds capacity");
            state.entries.resize(count);
            state.links.resize(count);
            for (uint32_t i = 0; i < count; ++i) {
                const auto& e = src[i];
                state.entries[i] = {e.key, e.value, e.next >= -1};
                state.links[i] = {e.hash, static_cast<uint32_t>(e.next), UINT32_MAX};
            }
        } else {
            if (count > state.entries.size()) site.error(3, "invalid dictionary count shrink");
            state.entries.resize(count);
            state.links.resize(count);
        }
        state.positions.clear();
        for (uint32_t i = 0; i < count; ++i) {
            if (state.entries[i].live) state.positions[state.entries[i].key] = i;
            state.links[i].previous = UINT32_MAX;
        }
        state.free.clear();
        if (ctx.free_count > 0) {
            std::vector<uint32_t> chain;
            chain.reserve(static_cast<size_t>(ctx.free_count));
            int32_t cur = ctx.free_list;
            for (int32_t k = 0; k < ctx.free_count; ++k) {
                if (cur < 0 || static_cast<uint32_t>(cur) >= count || state.entries[cur].live)
                    site.error(3, "corrupt dictionary free list");
                chain.push_back(static_cast<uint32_t>(cur));
                cur = -3 - interp::signed_bits(state.links[cur].next);
            }
            if (cur != -1) site.error(3, "unterminated dictionary free list");
            state.free.assign(chain.rbegin(), chain.rend());
        }
        for (uint32_t b = 0; b < state.buckets.size(); ++b) {
            uint32_t prev = UINT32_MAX;
            uint32_t cur = state.buckets[b] - 1u;
            uint32_t steps = 0;
            while (cur != UINT32_MAX) {
                if (cur >= count || !state.entries[cur].live || steps++ > count)
                    site.error(3, "corrupt dictionary bucket chain");
                state.links[cur].previous = prev;
                prev = cur;
                cur = state.links[cur].next;
            }
        }
        if (state.capacity >= ctx.old_capacity) map_items_ += state.capacity - ctx.old_capacity;
        else map_items_ -= ctx.old_capacity - state.capacity;
    }

    MutWord dictionary_mutation_service(const DictionaryMutation& graph, DictionaryMutation::Target target,
                                        MutContext& ctx, const MutArgs& args, Location site) {
        using M = DictionaryMutation;
        using W = MutWord;
        const auto first = args[0];
        switch (target) {
        case M::CreateSpan:
            if (first.role != W::PrimeField || first.bits != 1 || graph.primes.size() != 72)
                site.error(3, "invalid dictionary primes handle");
            return {W::PrimeSpan, graph.primes.size()};
        case M::UnsafeAdd:
            if (first.role != W::PrimeRef || args[1].role != W::Wide ||
                first.bits + args[1].bits >= graph.primes.size())
                site.error(3, "invalid dictionary prime offset");
            return {W::PrimeRef, first.bits + args[1].bits};
        case M::IsRefOrContains:
            return {W::Number, 0};
        case M::MathSqrt: {
            if (first.role != W::Double) site.error(3, "invalid dictionary sqrt argument");
            double value = 0.0;
            std::memcpy(&value, &first.bits, sizeof(double));
            const double root = std::sqrt(value);
            uint64_t out_bits = 0;
            std::memcpy(&out_bits, &root, sizeof(double));
            return {W::Double, out_bits};
        }
        case M::GetMethodTable:
            if (first.role == W::Buckets && first.bits) return {W::MethodTable, 1};
            if (first.role == W::Entries && first.bits) return {W::MethodTable, 2};
            site.error(3, "invalid dictionary array method table");
        case M::UnsafeAs:
            if ((first.role != W::Buckets && first.role != W::Entries) || !first.bits)
                site.error(3, "invalid dictionary raw array cast");
            return first;
        case M::UnsafeAddByteOffset:
            if (first.role != W::DataRef || args[1].role != W::Wide)
                site.error(3, "invalid dictionary byte offset");
            return {W::DataRef, first.bits + args[1].bits, first.aux, first.e_hash};
        case M::ClearWithoutRefs: {
            if (first.role != W::DataRef || args[1].role != W::Wide || first.bits < 8)
                site.error(3, "invalid dictionary array clear");
            const uint64_t byte_off = first.bits - 8;
            const uint64_t byte_len = args[1].bits;
            if (first.e_hash == 1) {
                if ((byte_off & 3u) || (byte_len & 3u)) site.error(3, "unaligned dictionary bucket clear");
                const auto start = byte_off / 4;
                const auto count = byte_len / 4;
                auto& vec = first.aux == 1 ? ctx.state.buckets : ctx.temp_buckets.at(first.aux - 2);
                if (start > vec.size() || count > vec.size() - start)
                    site.error(3, "dictionary bucket clear bounds");
                std::fill(vec.begin() + static_cast<ptrdiff_t>(start),
                          vec.begin() + static_cast<ptrdiff_t>(start + count), 0u);
                return {};
            }
            if (first.e_hash == 2) {
                if ((byte_off & 15u) || (byte_len & 15u)) site.error(3, "unaligned dictionary entry clear");
                const auto start = byte_off / 16;
                const auto count = byte_len / 16;
                const auto total = ctx.entry_length(first.aux, site);
                if (start > total || count > total - start) site.error(3, "dictionary entry clear bounds");
                for (uint64_t i = 0; i < count; ++i) {
                    const auto idx = static_cast<uint32_t>(start + i);
                    if (first.aux == 1) {
                        if (idx < ctx.state.entries.size()) {
                            ctx.state.entries[idx] = {0, 0, false};
                            ctx.state.links[idx] = {0, 0, UINT32_MAX};
                        }
                    } else {
                        ctx.temp_entries.at(first.aux - 2)[idx] = {};
                    }
                }
                return {};
            }
            site.error(3, "unknown dictionary array clear target");
        }
        case M::Memmove: {
            const auto dst = args[0];
            const auto src = args[1];
            const auto byte_len = args[2];
            if (dst.role != W::DataRef || src.role != W::DataRef || byte_len.role != W::Wide ||
                dst.e_hash != 2 || src.e_hash != 2 || dst.bits < 8 || src.bits < 8)
                site.error(3, "invalid dictionary array copy");
            const uint64_t dst_off = dst.bits - 8;
            const uint64_t src_off = src.bits - 8;
            if ((dst_off & 15u) || (src_off & 15u) || (byte_len.bits & 15u))
                site.error(3, "unaligned dictionary array copy");
            const auto dst_start = dst_off / 16;
            const auto src_start = src_off / 16;
            const auto count = byte_len.bits / 16;
            const auto dst_len = ctx.entry_length(dst.aux, site);
            const auto src_len = ctx.entry_length(src.aux, site);
            if (dst_start > dst_len || count > dst_len - dst_start ||
                src_start > src_len || count > src_len - src_start)
                site.error(3, "dictionary array copy bounds");
            std::vector<MutEntry> scratch(static_cast<size_t>(count));
            for (uint64_t i = 0; i < count; ++i)
                scratch[static_cast<size_t>(i)] = ctx.read_entry(src.aux, static_cast<uint32_t>(src_start + i), site);
            for (uint64_t i = 0; i < count; ++i)
                ctx.write_entry(dst.aux, static_cast<uint32_t>(dst_start + i), scratch[static_cast<size_t>(i)], site);
            return {};
        }
        case M::Resource:
            if (first.role != W::String) site.error(3, "invalid dictionary mutation resource");
            return {W::String, linked_resource_id(*graph.module, graph.module->image, first.low(), site)};
        case M::Format:
            if (first.role != W::String || args[1].role != W::Box)
                site.error(3, "invalid dictionary mutation format");
            return {W::String, strings_.create(linked_format(strings_.text(first.low()), 8, args[1].bits, &decimals_))};
        case M::NewArgException: {
            if (first.role != W::String) site.error(3, "invalid dictionary argument exception");
            const auto id = exception_id(graph.bodies[target].fn.method->type.c_str(), site);
            auto& error = exception_types_.at(id - 1);
            error.arity = 1;
            error.message = first.low();
            return {W::Exception, id};
        }
        case M::NewOutOfRange: {
            if (first.role != W::String) site.error(3, "invalid dictionary range exception");
            Call ctor{};
            ctor.builtin = Builtin::ExceptionCtor;
            ctor.id = static_cast<uint32_t>(ExceptionOp::Name);
            const auto err = exception_extra(ctor, {}, {{first.low(), Kind::String}}, site,
                                             graph.bodies[target].fn.method->type.c_str());
            return {W::Exception, err.bits};
        }
        default: site.error(3, "unsupported dictionary mutation service");
        }
    }

    MutWord dictionary_mutation_body(const DictionaryMutation& graph, const DictionaryLookup& lookup,
                                     DictionaryMutation::Target target, MutContext& ctx,
                                     const MutArgs& args, const Value& output, uint32_t depth, Location site) {
        using M = DictionaryMutation;
        using L = DictionaryLookup;
        using W = MutWord;
        if (!depth) site.error(7, "dictionary mutation call depth");
        if (target >= M::LookupValueType && target <= M::LookupConcurrent) {
            LookupArgs l_args{};
            L::Target l_target = L::Size;
            if (target == M::LookupValueType) {
                if (args[0].role != W::RuntimeType) site.error(3, "invalid dictionary type query");
                l_target = L::ValueType;
                l_args[0] = {LookupWord::RuntimeType, args[0].bits};
            } else if (target == M::LookupBucket) {
                if (args[0].role != W::Dictionary || args[0].bits != ctx.self_id || args[1].role != W::Number)
                    site.error(3, "invalid dictionary bucket call");
                l_target = L::Bucket;
                l_args[0] = {LookupWord::Dictionary, ctx.state.root};
                l_args[1] = {LookupWord::Number, args[1].low()};
            } else if (target == M::LookupDefaultComparer) {
                l_target = L::DefaultComparer;
            } else if (target == M::LookupEqual) {
                if (args[0].role != W::Comparer || !args[0].bits || args[1].role != W::Number ||
                    args[2].role != W::Number) site.error(3, "invalid dictionary equality call");
                l_target = L::Equal;
                l_args[0] = {LookupWord::Comparer, args[0].low()};
                l_args[1] = {LookupWord::Number, args[1].low()};
                l_args[2] = {LookupWord::Number, args[2].low()};
            } else if (target == M::LookupIntHash) {
                if (args[0].role != W::NumberRef) site.error(3, "invalid dictionary key hash");
                l_target = L::IntHash;
                l_args[0] = {LookupWord::NumberRef, args[0].low()};
            } else {
                l_target = L::Concurrent;
            }
            const auto res = lookup_body(lookup, l_target, ctx.state, l_args, {}, depth, site);
            if (target == M::LookupBucket) return {W::BucketRef, res.low()};
            if (target == M::LookupDefaultComparer) return {W::Comparer, res.low()};
            return {W::Number, res.low()};
        }
        const auto& body = graph.bodies[target];
        W stack[8]{};
        std::array<W, 8> locals{};
        size_t size = 0;
        const auto push = [&](W word) {
            if (size == 8 || word.role == W::Empty) site.error(3, "invalid dictionary mutation push");
            stack[size++] = word;
        };
        const auto pop = [&]() {
            if (!size) site.error(3, "invalid dictionary mutation pop");
            return stack[--size];
        };
        const auto take = [&](W::Role role) {
            const auto word = pop();
            if (word.role != role) site.error(3, "invalid dictionary mutation operand");
            return word;
        };
        for (size_t pc = 0; pc < body.fn.code.size();) {
            if (!remaining_) site.error(7, "dictionary mutation instruction budget");
            --remaining_;
            const auto field = body.fields[pc];
            const auto& ins = body.fn.code[pc++];
            switch (ins.op) {
            case 2: case 3: case 4: case 5: push(args.at(ins.operand)); break;
            case 6: case 7: case 8: case 9: case 0x11: push(locals.at(ins.operand)); break;
            case 10: case 11: case 12: case 13: case 0x13: locals.at(ins.operand) = pop(); break;
            case 0x0f: {
                const auto argument = args.at(ins.operand);
                if (target == M::FromHandle) {
                    if (argument.role != W::TypeHandle) site.error(3, "invalid dictionary type handle arg");
                    push({W::HandleRef, argument.bits});
                } else {
                    if (argument.role != W::Number) site.error(3, "invalid dictionary number arg ref");
                    push({W::NumberRef, argument.low()});
                }
                break;
            }
            case 0x12:
                if (target != M::GetPrime || ins.operand != 0) site.error(3, "invalid dictionary local ref");
                push({W::PrimeSpanRef, ins.operand});
                break;
            case 0x14: push({W::Comparer, 0}); break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1e: case 0x1f: case 0x20:
                push({W::Number, ins.operand});
                break;
            case 0x25: {
                const auto top = pop();
                push(top);
                push(top);
                break;
            }
            case 0x26: pop(); break;
            case 0x28: case 0x6f: case 0x73: {
                const auto child = body.calls.at(pc - 1);
                if (child >= M::Size || !graph.bodies[child].fn.method)
                    site.error(3, "unbound dictionary mutation call");
                const auto& method = *graph.bodies[child].fn.method;
                const auto count = method.parameter_count + (ins.op != 0x73 && (method.flags & 0x10u) == 0);
                MutArgs inputs{};
                if (count > size || count > inputs.size()) site.error(3, "invalid dictionary mutation args");
                for (size_t i = count; i > 0; --i) inputs[i - 1] = pop();
                if (ins.op == 0x6f && !ins.constraint && !inputs[0].bits)
                    site.error(6, "System.NullReferenceException");
                const bool service = child >= M::CreateSpan;
                if (!service && depth <= 1) site.error(7, "dictionary mutation nested depth");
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
                    const auto res = dictionary_mutation_service(graph, child, ctx, inputs, site);
                    if (res.role != W::Empty) push(res);
                    break;
                }
#ifdef NOVACLR_BCL_AUDIT
                try {
#endif
                    const auto res = dictionary_mutation_body(graph, lookup, child, ctx, inputs,
                                                              output, depth - 1, site);
                    if (res.role != W::Empty) push(res);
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
                const bool returns_void =
                    M::is_constructor(target) || target == M::Add || target == M::SetItem || target == M::Clear ||
                    target == M::TrimExcess || target == M::TrimExcessCap || target == M::ObjectCtor ||
                    target == M::Resize || target == M::ResizeFull || target == M::CopyEntries ||
                    target == M::ArrayClear1 || target == M::ArrayClear3 || target == M::ArrayCopy3;
                if (returns_void) {
                    if (size) site.error(3, "unexpected dictionary mutation return value");
                    return {};
                }
                const auto expected =
                    target == M::GetComparer ? W::Comparer :
                    target == M::FastModMult || target == M::NativeLength ? W::Wide :
                    target == M::Primes ? W::PrimeSpan :
                    target == M::SpanItem ? W::PrimeRef :
                    target == M::ArrayDataRef ? W::DataRef :
                    target == M::FromHandle ? W::RuntimeType :
                    target == M::GetDuplicate ? W::Exception :
                    target == M::ArgumentName || target == M::DuplicateText || target == M::OverflowText ? W::String :
                    W::Number;
                if (size != 1 || stack[0].role != expected) site.error(3, "invalid dictionary mutation result");
                return pop();
            }
            case 0x2b: case 0x38: pc = ins.target; break;
            case 0x2c: case 0x2d: case 0x39: case 0x3a: {
                const auto cond = pop();
                if (cond.role != W::Number && cond.role != W::Box && cond.role != W::Comparer &&
                    cond.role != W::Buckets && cond.role != W::Entries && cond.role != W::RuntimeType)
                    site.error(3, "invalid dictionary mutation branch");
                const bool truth = cond.role == W::Box || cond.bits != 0;
                if (truth == (ins.op == 0x2d || ins.op == 0x3a)) pc = ins.target;
                break;
            }
            case 0x2e: case 0x2f: case 0x31: case 0x32: case 0x33:
            case 0x35: case 0x36: case 0x37: case 0x3c: case 0x40: {
                const auto right = pop();
                const auto left = take(right.role);
                bool take_branch = false;
                if (right.role == W::Number) {
                    const uint32_t ul = left.low(), ur = right.low();
                    const int32_t sl = interp::signed_bits(ul), sr = interp::signed_bits(ur);
                    switch (ins.op) {
                    case 0x2e: take_branch = ul == ur; break;
                    case 0x2f: case 0x3c: take_branch = sl >= sr; break;
                    case 0x31: take_branch = sl <= sr; break;
                    case 0x32: take_branch = sl < sr; break;
                    case 0x33: case 0x40: take_branch = ul != ur; break;
                    case 0x35: take_branch = ul > ur; break;
                    case 0x36: take_branch = ul <= ur; break;
                    case 0x37: take_branch = ul < ur; break;
                    default: break;
                    }
                } else if (right.role == W::Wide) {
                    const uint64_t ul = left.bits, ur = right.bits;
                    switch (ins.op) {
                    case 0x35: take_branch = ul > ur; break;
                    case 0x36: take_branch = ul <= ur; break;
                    case 0x37: take_branch = ul < ur; break;
                    default: site.error(3, "unsupported wide dictionary branch");
                    }
                } else if (right.role == W::Comparer || right.role == W::RuntimeType) {
                    if (ins.op == 0x2e) take_branch = left.bits == right.bits;
                    else if (ins.op == 0x33) take_branch = left.bits != right.bits;
                    else site.error(3, "unsupported reference dictionary branch");
                } else {
                    site.error(3, "invalid dictionary compare operand");
                }
                if (take_branch) pc = ins.target;
                break;
            }
            case 0x45: {
                const auto index = take(W::Number).low();
                if (index < ins.targets.size()) pc = ins.targets[index];
                break;
            }
            case 0x4a: {
                const auto ref = pop();
                if (ref.role == W::BucketRef) push({W::Number, ctx.state.buckets.at(ref.low())});
                else if (ref.role == W::PrimeRef)
                    push({W::Number, static_cast<uint32_t>(graph.primes.at(ref.low()))});
                else site.error(3, "invalid dictionary indirect load");
                break;
            }
            case 0x54: {
                const auto val = take(W::Number).low();
                const auto ref = take(W::BucketRef);
                ctx.state.buckets.at(ref.low()) = val;
                if (!ctx.dirty_full) {
                    if (target == M::TryInsert) ctx.inserted_idx = static_cast<int32_t>(val) - 1;
                    else if (target == M::Remove || target == M::RemoveOut) {
                        ctx.removed_prev = UINT32_MAX;
                        ctx.removed_next = val - 1u;
                    }
                }
                break;
            }
            case 0x58: case 0x59: case 0x5a: case 0x5c: case 0x5d: case 0x5f: case 0x60: {
                const auto right = pop();
                const auto left = take(right.role);
                if (left.role == W::Number) {
                    const uint32_t ul = left.low(), ur = right.low();
                    uint32_t out = 0;
                    switch (ins.op) {
                    case 0x58: out = ul + ur; break;
                    case 0x59: out = ul - ur; break;
                    case 0x5a: out = ul * ur; break;
                    case 0x5c:
                        if (!ur) site.error(6, "System.DivideByZeroException");
                        out = ul / ur;
                        break;
                    case 0x5d: {
                        const int32_t sl = interp::signed_bits(ul), sr = interp::signed_bits(ur);
                        if (!sr) site.error(6, "System.DivideByZeroException");
                        if (sl == INT32_MIN && sr == -1) site.error(6, "System.OverflowException");
                        out = static_cast<uint32_t>(sl % sr);
                        break;
                    }
                    case 0x5f: out = ul & ur; break;
                    case 0x60: out = ul | ur; break;
                    default: break;
                    }
                    push({W::Number, out});
                } else if (left.role == W::Wide) {
                    const uint64_t ul = left.bits, ur = right.bits;
                    uint64_t out = 0;
                    switch (ins.op) {
                    case 0x58: out = ul + ur; break;
                    case 0x59: out = ul - ur; break;
                    case 0x5a: out = ul * ur; break;
                    case 0x5c:
                        if (!ur) site.error(6, "System.DivideByZeroException");
                        out = ul / ur;
                        break;
                    default: site.error(3, "unsupported wide dictionary arithmetic");
                    }
                    push({W::Wide, out});
                } else {
                    site.error(3, "invalid dictionary arithmetic operand");
                }
                break;
            }
            case 0x69: {
                const auto word = pop();
                if (word.role == W::Double) {
                    double d = 0.0;
                    std::memcpy(&d, &word.bits, sizeof(double));
                    push({W::Number, static_cast<uint32_t>(static_cast<int32_t>(d))});
                } else if (word.role == W::Number || word.role == W::Wide) {
                    push({W::Number, word.low()});
                } else {
                    site.error(3, "invalid dictionary conv.i4");
                }
                break;
            }
            case 0x6a:
                push({W::Wide, static_cast<uint64_t>(static_cast<int64_t>(interp::signed_bits(take(W::Number).low())))});
                break;
            case 0x6c: {
                const double d = static_cast<double>(interp::signed_bits(take(W::Number).low()));
                uint64_t dbits = 0;
                std::memcpy(&dbits, &d, sizeof(double));
                push({W::Double, dbits});
                break;
            }
            case 0x6e:
                push({W::Wide, static_cast<uint64_t>(take(W::Number).low())});
                break;
            case 0x72:
                push({W::String, strings_.symbol(graph.literals.at(ins.operand))});
                break;
            case 0x75: {
                const auto obj = pop();
                if (target != M::TypeEqual || ins.operand != graph.runtime_type || obj.role != W::RuntimeType)
                    site.error(3, "unsupported dictionary isinst");
                push(obj);
                break;
            }
            case 0x7a: {
                const auto id = take(W::Exception).low();
                if (!id || size) site.error(3, "invalid dictionary mutation exception");
                const auto& method = *body.fn.method;
#ifdef NOVACLR_BCL_AUDIT
                const auto* digest = graph.module->image.sha256.data();
                priority_linked(digest, method.token, ins.il, 0, digest, method.token,
                                method.type.c_str(), method.name.c_str(), "throw");
#endif
                throw Raised{{6, method.token, ins.il, exception_types_.at(id - 1).reason, &graph.module->image}, id};
            }
            case 0x7b: case 0x7c: {
                const auto owner = pop();
                switch (field) {
                case M::Buckets:
                    if (owner.role != W::Dictionary || owner.bits != ctx.self_id)
                        site.error(3, "invalid dictionary buckets owner");
                    push({W::Buckets, ctx.buckets_id});
                    break;
                case M::Entries:
                    if (owner.role != W::Dictionary || owner.bits != ctx.self_id)
                        site.error(3, "invalid dictionary entries owner");
                    push({W::Entries, ctx.entries_id});
                    break;
                case M::CountField:
                    if (owner.role != W::Dictionary || owner.bits != ctx.self_id)
                        site.error(3, "invalid dictionary count owner");
                    push({W::Number, static_cast<uint32_t>(ctx.count)});
                    break;
                case M::FreeList:
                    if (owner.role != W::Dictionary || owner.bits != ctx.self_id)
                        site.error(3, "invalid dictionary freeList owner");
                    push({W::Number, static_cast<uint32_t>(ctx.free_list)});
                    break;
                case M::FreeCount:
                    if (owner.role != W::Dictionary || owner.bits != ctx.self_id)
                        site.error(3, "invalid dictionary freeCount owner");
                    push({W::Number, static_cast<uint32_t>(ctx.free_count)});
                    break;
                case M::Version:
                    if (owner.role != W::Dictionary || owner.bits != ctx.self_id)
                        site.error(3, "invalid dictionary version owner");
                    push({W::Number, ctx.state.version});
                    break;
                case M::Comparer:
                    if (owner.role != W::Dictionary || owner.bits != ctx.self_id)
                        site.error(3, "invalid dictionary comparer owner");
                    push({W::Comparer, 0});
                    break;
                case M::EntryHash: case M::EntryNext: case M::EntryKey: case M::EntryValue: {
                    if (owner.role != W::EntryRef) site.error(3, "invalid dictionary entry owner");
                    if (ins.op == 0x7c) site.error(3, "unexpected dictionary entry field address");
                    const auto e = ctx.read_entry(owner.aux, owner.low(), site);
                    const uint32_t val =
                        field == M::EntryHash ? e.hash :
                        field == M::EntryNext ? static_cast<uint32_t>(e.next) :
                        field == M::EntryKey ? static_cast<uint32_t>(e.key) :
                        static_cast<uint32_t>(e.value);
                    push({W::Number, val});
                    break;
                }
                case M::RuntimeClass:
                    if (owner.role != W::HandleRef) site.error(3, "invalid dictionary runtime handle");
                    push({W::RuntimeType, owner.bits});
                    break;
                case M::SpanLengthField:
                    if (owner.role != W::PrimeSpanRef) site.error(3, "invalid dictionary prime span");
                    push({W::Number, static_cast<uint32_t>(graph.primes.size())});
                    break;
                case M::SpanRef:
                    if (owner.role != W::PrimeSpanRef) site.error(3, "invalid dictionary prime ref");
                    push({W::PrimeRef, 0});
                    break;
                case M::RawDataField:
                    if (ins.op != 0x7c || (owner.role != W::Buckets && owner.role != W::Entries) || !owner.bits)
                        site.error(3, "invalid dictionary raw data field");
                    push({W::DataRef, 0, owner.low(), owner.role == W::Buckets ? 1u : 2u});
                    break;
                case M::RawArrayData:
                    if (ins.op != 0x7c || (owner.role != W::Buckets && owner.role != W::Entries) || !owner.bits)
                        site.error(3, "invalid dictionary raw array data");
                    push({W::DataRef, 8, owner.low(), owner.role == W::Buckets ? 1u : 2u});
                    break;
                case M::RawArrayLength:
                    if (owner.role == W::Buckets) push({W::Number, ctx.bucket_length(owner.low(), site)});
                    else if (owner.role == W::Entries) push({W::Number, ctx.entry_length(owner.low(), site)});
                    else site.error(3, "invalid dictionary raw array length");
                    break;
                case M::MtComponentSize:
                    if (owner.role != W::MethodTable) site.error(3, "invalid dictionary MT component size");
                    push({W::Number, owner.bits == 1 ? 4u : 16u});
                    break;
                case M::MtFlags:
                    if (owner.role != W::MethodTable) site.error(3, "invalid dictionary MT flags");
                    push({W::Number, 0});
                    break;
                case M::MtBaseSize:
                    if (owner.role != W::MethodTable) site.error(3, "invalid dictionary MT base size");
                    push({W::Number, 24u});
                    break;
                default: site.error(3, "invalid dictionary mutation field load");
                }
                break;
            }
            case 0x7d: {
                const auto val = pop();
                const auto owner = pop();
                switch (field) {
                case M::Buckets: {
                    if (owner.role != W::Dictionary || owner.bits != ctx.self_id ||
                        val.role != W::Buckets || val.bits < 2)
                        site.error(3, "invalid dictionary buckets store");
                    auto& vec = ctx.temp_buckets.at(val.low() - 2);
                    ctx.state.buckets = std::move(vec);
                    ctx.state.capacity = static_cast<uint32_t>(ctx.state.buckets.size());
                    ctx.buckets_id = 1;
                    ctx.dirty_full = true;
                    break;
                }
                case M::Entries:
                    if (owner.role != W::Dictionary || owner.bits != ctx.self_id ||
                        val.role != W::Entries || val.bits < 2)
                        site.error(3, "invalid dictionary entries store");
                    ctx.entries_id = val.low();
                    ctx.dirty_full = true;
                    break;
                case M::Multiplier:
                    if (owner.role != W::Dictionary || owner.bits != ctx.self_id || val.role != W::Wide)
                        site.error(3, "invalid dictionary multiplier store");
                    ctx.state.multiplier = val.bits;
                    break;
                case M::CountField:
                    if (owner.role != W::Dictionary || owner.bits != ctx.self_id || val.role != W::Number)
                        site.error(3, "invalid dictionary count store");
                    ctx.count = interp::signed_bits(val.low());
                    if (ctx.entries_id == 1) {
                        if (ctx.count > static_cast<int32_t>(ctx.state.entries.size())) {
                            if (static_cast<uint32_t>(ctx.count) > ctx.old_capacity)
                                site.error(3, "dictionary count exceeds live capacity");
                            ctx.state.entries.resize(static_cast<size_t>(ctx.count));
                            ctx.state.links.resize(static_cast<size_t>(ctx.count));
                        } else if (ctx.count < static_cast<int32_t>(ctx.state.entries.size())) {
                            ctx.dirty_full = true;
                        }
                    }
                    break;
                case M::FreeList:
                    if (owner.role != W::Dictionary || owner.bits != ctx.self_id || val.role != W::Number)
                        site.error(3, "invalid dictionary freeList store");
                    ctx.free_list = interp::signed_bits(val.low());
                    break;
                case M::FreeCount: {
                    if (owner.role != W::Dictionary || owner.bits != ctx.self_id || val.role != W::Number)
                        site.error(3, "invalid dictionary freeCount store");
                    const int32_t next_free = interp::signed_bits(val.low());
                    if (target == M::TryInsert && next_free == ctx.free_count - 1) ctx.popped_free = true;
                    ctx.free_count = next_free;
                    break;
                }
                case M::Version:
                    if (owner.role != W::Dictionary || owner.bits != ctx.self_id || val.role != W::Number)
                        site.error(3, "invalid dictionary version store");
                    ctx.state.version = val.low();
                    break;
                case M::Comparer:
                    if (owner.role != W::Dictionary || owner.bits != ctx.self_id || val.role != W::Comparer)
                        site.error(3, "invalid dictionary comparer store");
                    if (val.bits) site.error(5, "unsupported dictionary comparer");
                    break;
                case M::EntryHash: case M::EntryNext: case M::EntryKey: case M::EntryValue: {
                    if (owner.role != W::EntryRef || val.role != W::Number)
                        site.error(3, "invalid dictionary entry store");
                    auto e = ctx.read_entry(owner.aux, owner.low(), site);
                    if (field == M::EntryHash) e.hash = val.low();
                    else if (field == M::EntryNext) {
                        e.next = interp::signed_bits(val.low());
                        if (!ctx.dirty_full && (target == M::Remove || target == M::RemoveOut)) {
                            if (e.next >= -1) {
                                ctx.removed_prev = owner.low();
                                ctx.removed_next = static_cast<uint32_t>(e.next);
                            } else {
                                ctx.removed_idx = static_cast<int32_t>(owner.low());
                            }
                        }
                    } else if (field == M::EntryKey) e.key = interp::signed_bits(val.low());
                    else e.value = interp::signed_bits(val.low());
                    ctx.write_entry(owner.aux, owner.low(), e, site);
                    break;
                }
                default: site.error(3, "invalid dictionary mutation field store");
                }
                break;
            }
            case 0x81: {
                const auto val = pop();
                const auto dst = pop();
                if (dst.role == W::OutRef && val.role == W::Number) {
                    write(output, {val.low()}, site);
                } else if (dst.role == W::EntryRef && val.role == W::EntryValue) {
                    ctx.write_entry(dst.aux, dst.low(), {val.e_hash, val.e_next, val.e_key, val.e_val}, site);
                } else {
                    site.error(3, "invalid dictionary stobj");
                }
                break;
            }
            case 0x8c: push({W::Box, take(W::Number).low()}); break;
            case 0x8d: {
                const int32_t len = interp::signed_bits(take(W::Number).low());
                if (len < 0) site.error(6, "System.OverflowException");
                const auto ulen = static_cast<uint32_t>(len);
                if (ulen > ctx.old_capacity && ulen - ctx.old_capacity > (1u << 20) - map_items_)
                    site.error(7, "dictionary element budget exhausted");
                if (ins.operand == graph.integer) {
                    ctx.temp_buckets.emplace_back(ulen, 0u);
                    push({W::Buckets, ctx.temp_buckets.size() + 1});
                } else if (ins.operand == graph.entry_spec) {
                    ctx.temp_entries.emplace_back(ulen);
                    push({W::Entries, ctx.temp_entries.size() + 1});
                } else {
                    site.error(3, "invalid dictionary newarr element");
                }
                break;
            }
            case 0x8e: {
                const auto arr = pop();
                if (arr.role == W::Buckets && arr.bits) push({W::Number, ctx.bucket_length(arr.low(), site)});
                else if (arr.role == W::Entries && arr.bits) push({W::Number, ctx.entry_length(arr.low(), site)});
                else site.error(3, "invalid dictionary ldlen");
                break;
            }
            case 0x8f: {
                const auto idx = take(W::Number).low();
                const auto arr = take(W::Entries);
                if (!arr.bits || idx >= ctx.entry_length(arr.low(), site))
                    site.error(6, "System.IndexOutOfRangeException");
                push({W::EntryRef, idx, arr.low()});
                break;
            }
            case 0xa3: {
                const auto idx = take(W::Number).low();
                const auto arr = take(W::Entries);
                const auto e = ctx.read_entry(arr.low(), idx, site);
                push({W::EntryValue, 0, 0, e.hash, e.next, e.key, e.value});
                break;
            }
            case 0xd0:
                if (target == M::Primes) push({W::PrimeField, 1});
                else if (ins.operand == graph.string_type) push({W::TypeHandle, graph.string_type});
                else push({W::TypeHandle, graph.integer});
                break;
            case 0xd3:
                push({W::Wide, static_cast<uint64_t>(static_cast<int64_t>(interp::signed_bits(take(W::Number).low())))});
                break;
            case 0xe0:
                push({W::Wide, static_cast<uint64_t>(take(W::Number).low())});
                break;
            case 0xfe01: case 0xfe03: {
                const auto right = pop();
                const auto left = take(right.role);
                const bool cmp = ins.op == 0xfe01 ? left.bits == right.bits : left.bits > right.bits;
                push({W::Number, static_cast<uint32_t>(cmp)});
                break;
            }
            case 0xfe15: {
                take(W::OutRef);
                write(output, {0}, site);
                break;
            }
            case 0xfe1c:
                if (ins.operand != graph.intptr_type) site.error(3, "invalid dictionary sizeof");
                push({W::Number, 8u});
                break;
            default: site.error(3, "unexpected dictionary mutation instruction");
            }
        }
        site.error(3, "missing dictionary mutation return");
    }

    PairWord pair_mutate(PairCollection::Target target, MapState& state, const PairInputs& inputs,
                         uint32_t depth, Location site) {
        using M = DictionaryMutation;
        using W = MutWord;
        const auto* graph = plan_.dependencies->dictionary_mutation();
        const auto* lookup = plan_.dependencies->dictionary_lookup();
        if (!graph || !lookup || state.buckets.size() != state.capacity ||
            state.links.size() != state.entries.size())
            site.error(3, "invalid dictionary mutation projection");
        if (inputs[0].role != PairWord::Receiver || inputs[0].bits != state.root ||
            inputs[1].role != PairWord::Number)
            site.error(3, "invalid dictionary pair mutation operands");
        MutContext ctx{state, state.root, state.capacity, static_cast<int32_t>(state.entries.size()),
                       state.free.empty() ? (state.capacity ? -1 : 0) : static_cast<int32_t>(state.free.back()),
                       static_cast<int32_t>(state.free.size()),
                       state.capacity ? 1u : 0u, state.capacity ? 1u : 0u};
        MutArgs args{};
        args[0] = {W::Dictionary, state.root};
        args[1] = {W::Number, inputs[1].bits};
        M::Target entry_target = M::Remove;
        if (target == PairCollection::TryInsert) {
            if (inputs[2].role != PairWord::Number || inputs[3].role != PairWord::Number)
                site.error(3, "invalid dictionary pair insert operands");
            args[2] = {W::Number, inputs[2].bits};
            args[3] = {W::Number, inputs[3].bits};
            entry_target = M::TryInsert;
        }
        const auto result = dictionary_mutation_body(*graph, *lookup, entry_target, ctx, args, {}, depth, site);
        dictionary_mutation_commit(ctx, site);
        return {PairWord::Number, result.low()};
    }

    void dictionary_mutation_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                                  const DictionaryMutation& graph, const DictionaryLookup& lookup,
                                  DictionaryMutation::Target target) {
        using M = DictionaryMutation;
        using W = MutWord;
        const bool ctor = M::is_constructor(target);
        const auto count = bound.signature.parameters.size();
        if (!bound.signature.instance || frame.stack.size() < count + (ctor ? 0u : 1u) ||
            (ctor ? ins.op != 0x73 : (ins.op != 0x28 && ins.op != 0x6f)) ||
            ins.constraint || bound.method != ins.operand)
            site.error(3, "invalid dictionary mutation call");
        if (frames_.size() >= depth_) site.error(7, "dictionary mutation call depth");
        const auto base = frame.stack.size() - count - (ctor ? 0u : 1u);
        MutArgs args{};
        Value output{};
        if (ctor) {
            if (maps_.size() >= 4096) site.error(7, "dictionary object budget exhausted");
            MapState draft{};
            draft.family = map_hash;
            draft.root = 1;
            args[0] = {W::Dictionary, 1};
            for (size_t i = 0; i < count; ++i) {
                const auto& param = bound.signature.parameters[i];
                const auto& val = frame.stack[base + i];
                if (param.kind == Kind::I32) {
                    if (val.kind != Kind::I32) site.error(3, "invalid dictionary capacity arg");
                    args[i + 1] = {W::Number, val.bits};
                } else {
                    if (val.bits && val.kind != Kind::IntComparer) site.error(3, "invalid dictionary comparer arg");
                    args[i + 1] = {W::Comparer, val.bits};
                }
            }
            MutContext ctx{draft, 1, 0, 0, 0, 0, 0, 0};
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
                dictionary_mutation_body(graph, lookup, target, ctx, args, output,
                                         depth_ - static_cast<uint32_t>(frames_.size()), site);
                dictionary_mutation_commit(ctx, site);
                maps_.push_back(std::move(draft));
                const auto id = static_cast<uint32_t>(maps_.size());
                maps_.back().root = id;
                frame.stack.resize(base);
                frame.stack.push_back({id, Kind::IntMap});
#ifdef NOVACLR_BCL_AUDIT
            } catch (...) {
                leave(true);
                throw;
            }
            leave(false);
#endif
            return;
        }
        const auto receiver = frame.stack[base];
        if (ins.op == 0x6f) site.nonnull(receiver);
        if (!receiver.bits) site.error(6, "System.NullReferenceException");
        if (receiver.kind != Kind::IntMap || receiver.bits > maps_.size())
            site.error(3, "invalid dictionary mutation receiver");
        auto& state = cursor_map(receiver.bits, site);
        if (state.buckets.size() != state.capacity || state.links.size() != state.entries.size())
            site.error(3, "invalid dictionary mutation storage");
        args[0] = {W::Dictionary, state.root};
        for (size_t i = 0; i < count; ++i) {
            const auto& param = bound.signature.parameters[i];
            const auto& val = frame.stack[base + 1 + i];
            if (param.kind == Kind::ByRef) {
                output = val;
                args[i + 1] = {W::OutRef};
            } else {
                if (val.kind != Kind::I32) site.error(3, "invalid dictionary mutation integer arg");
                args[i + 1] = {W::Number, val.bits};
            }
        }
        MutContext ctx{state, state.root, state.capacity, static_cast<int32_t>(state.entries.size()),
                       state.free.empty() ? (state.capacity ? -1 : 0) : static_cast<int32_t>(state.free.back()),
                       static_cast<int32_t>(state.free.size()),
                       state.capacity ? 1u : 0u, state.capacity ? 1u : 0u};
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
            const auto result = dictionary_mutation_body(graph, lookup, target, ctx, args, output,
                                                         depth_ - static_cast<uint32_t>(frames_.size()), site);
            dictionary_mutation_commit(ctx, site);
            frame.stack.resize(base);
            if (bound.signature.result.kind != Kind::Void) {
                if (result.role == W::Comparer) frame.stack.push_back({result.low(), Kind::IntComparer});
                else frame.stack.push_back({result.low()});
            }
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif
    }
