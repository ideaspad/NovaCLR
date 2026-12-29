    // Stage the private static fields for this invocation until the root
    // returns. No partially initialized object, lock, or hash slot survives
    // a failed lookup, a bad image, or a budget abort.
    struct CacheState {
        // Each constructor field from Method through KeepAlive is written once.
        static constexpr uint32_t complete =
            (1u << (static_cast<uint32_t>(MethodCacheProgram::Field::KeepAlive) -
                    static_cast<uint32_t>(MethodCacheProgram::Field::Method) + 1)) - 1;
        std::array<Query::MethodStore::Table, 2> tables{};
        uint32_t current = 0, allocated = 0, constructing = 0, fields = 0, seed = 0;
        bool initialized = false, has_lock = false, taken = false;
    } cache_state{};

    void publish_cache() {
        if (!cache_state.current) return;
        catalog.table = std::move(cache_state.tables.at(cache_state.current - 1));
        catalog.has_lock = cache_state.has_lock;
        catalog.seed = cache_state.seed;
        catalog.initialized = cache_state.initialized;
    }

    Query::MethodStore::Table& method_table(uint32_t slot) {
        require(slot && slot <= cache_state.allocated && slot <= cache_state.tables.size(), "invalid cache storage");
        return cache_state.tables[slot - 1];
    }

    Item cache_key(Item slot) {
        require(slot.tag == Tag::CacheKey && slot.bits, "invalid cache key address");
        const auto& keys = method_table(slot.address).keys;
        require(slot.bits <= keys.size(), "invalid cache key index");
        return {keys[slot.word() - 1], Tag::Method};
    }

    uint32_t byte_offset(Item bytes) const {
        require(comparison && comparison->read && bytes.tag == Tag::BoxBytes && bytes.bits == 1 &&
                bytes.address <= comparison->size, "invalid boxed byte address");
        return bytes.address;
    }

    Item cache_service(MethodCacheProgram::Op op, const Inputs& inputs) {
        using Op = MethodCacheProgram::Op;
        const auto first = inputs[0];
        switch (op) {
        case Op::AsBytes:
            byte_offset(first);
            return first;
        case Op::Advance: case Op::Retreat: {
            const auto offset = byte_offset(first);
            const auto step = inputs[1];
            require(step.tag == Tag::Number && step.bits <= (op == Op::Advance ? comparison->size - offset : offset),
                    "invalid boxed byte step");
            return {1, Tag::BoxBytes, op == Op::Advance ? offset + step.word() : offset - step.word()};
        }
        case Op::ReadWord: {
            const auto offset = byte_offset(first);
            require(comparison->size - offset >= 4, "incomplete hash word");
            uint32_t word = 0;
            for (uint32_t i = 0; i < 4; ++i)
                word |= uint32_t{comparison->read(0, offset + i)} << (8 * i);
            return {word};
        }
        case Op::Before: return {byte_offset(first) < byte_offset(inputs[1])};
        case Op::Distance: {
            const auto start = byte_offset(first);
            const auto end = byte_offset(inputs[1]);
            require(start <= end && end - start <= INT32_MAX, "invalid hash byte range");
            return {end - start};
        }
        case Op::Allocator:
            // Only the current, non-collectible input module reaches this graph.
            require(method_instance(method_handle_id(first)) && method_owner(first).module == 2,
                    "unsupported method allocator");
            return {};
        case Op::Attributes: {
            const auto token = method_definition(method_handle_id(first));
            return {plan.image->methods.at((token & mask) - 1).flags};
        }
        case Op::PrimeSpan:
            require(first.tag == Tag::Record && first.bits == 1 && !first.address &&
                    cache_program->primes.size() == 288, "invalid cache prime handle");
            return {cache_program->primes.size() / 4, Tag::PrimeSpan};
        case Op::Offset: {
            require(first.tag == Tag::PrimeData && first.bits && inputs[1].tag == Tag::Number &&
                    inputs[1].bits < first.bits, "invalid cache prime index");
            return {first.bits, Tag::PrimeData, inputs[1].word()};
        }
        case Op::Cast:
            require(first.tag == Tag::CacheSlotAddress || first.tag == Tag::CacheKey ||
                    first.tag == Tag::CacheStorage || first.tag == Tag::Method, "invalid cache volatile access");
            return first;
        case Op::IsNull:
            require(first.tag == Tag::LockAddress, "invalid cache lock address");
            return {!first.bits};
        case Op::Exchange: {
            require(concrete(first, Tag::LockAddress) == 1 && concrete(inputs[1], Tag::Lock) == 1 &&
                    !inputs[2].bits, "invalid lock exchange");
            const auto old = cache_state.has_lock;
            cache_state.has_lock = true;
            return {old, Tag::Lock};
        }
        case Op::Acquire: case Op::Release: {
            const bool acquire = op == Op::Acquire;
            require(concrete(first, Tag::Lock) == 1 && cache_state.has_lock &&
                    cache_state.taken != acquire, "invalid method cache monitor");
            cache_state.taken = acquire;
            return {acquire};
        }
        case Op::Entropy:
            require(!first.bits && inputs[1].tag == Tag::Address && inputs[2].bits == sizeof(uint32_t) &&
                    inputs[3].bits == 2 && !cache_state.initialized, "invalid hash seed request");
            try {
                std::random_device entropy;
                reference(inputs[1]) = {entropy()};
            } catch (const std::exception&) {
                throw StorageError{5, "method cache entropy unavailable"};
            }
            return {};
        default: throw metadata::ParseError{5, 0, "unavailable method cache service"};
        }
    }

    uint32_t hash_field(MethodCacheProgram::Field field, Item object) {
        using Field = MethodCacheProgram::Field;
        const auto start = concrete(reference(object), Tag::HashAccumulator);
        const auto index = static_cast<uint32_t>(field) - static_cast<uint32_t>(Field::V1);
        require(index < 8 && start + index < slots.size(), "invalid hash field");
        return start + index;
    }

    Item cache_field(MethodCacheProgram::Field field, Item object, bool address) {
        using Field = MethodCacheProgram::Field;
        if (field >= Field::V1 && field <= Field::HashLength) {
            const auto slot = hash_field(field, object);
            return address ? Item{slot, Tag::Address} : at(slot);
        }
        switch (field) {
        case Field::NativeHandle: return {native_handle(concrete(object, Tag::Type)), Tag::Wide};
        case Field::StaticTable:
            require(address, "invalid generic table load");
            return {1, Tag::CacheTable};
        case Field::Lock:
            return address ? Item{1, Tag::LockAddress} : Item{cache_state.has_lock, Tag::Lock};
        case Field::Seed:
            require(cache_state.initialized, "uninitialized method hash seed");
            return {cache_state.seed};
        case Field::Zero: return {};
        case Field::Method:
            if (address) return {concrete(object, Tag::Method), Tag::MethodAddress};
            return read(Member::MethodPointer, object);
        case Field::Cache: return read(Member::MethodCacheOwner, object);
        case Field::Declaring: return read(Member::Declaring, object);
        case Field::VolatileValue:
            if (object.tag == Tag::CacheKey) return cache_key(object);
            require(concrete(object, Tag::CacheSlotAddress) == 1, "invalid volatile table read");
            return {cache_state.current, Tag::CacheStorage};
        case Field::Table:
            require(concrete(object, Tag::CacheTable) == 1, "invalid method table access");
            return address ? Item{1, Tag::CacheSlotAddress} : Item{cache_state.current, Tag::CacheStorage};
        case Field::Keys: case Field::Values: case Field::Count: {
            const auto id = concrete(object, Tag::CacheStorage);
            const auto& table = method_table(id);
            if (field == Field::Count) return {table.count};
            require(!table.keys.empty() && table.keys.size() == table.values.size(), "invalid method table shape");
            return {id, field == Field::Keys ? Tag::CacheKeys : Tag::CacheValues};
        }
        case Field::Data: case Field::Length: {
            const auto span = reference(object);
            if (span.tag == Tag::HashSpan) {
                require(!address && comparison && span.address <= comparison->size &&
                        span.bits <= comparison->size - span.address, "invalid hash span");
                return field == Field::Data ? Item{1, Tag::BoxBytes, span.address} : Item{span.bits};
            }
            const auto length = concrete(reference(object), Tag::PrimeSpan);
            return {length, field == Field::Data ? Tag::PrimeData : Tag::Number};
        }
        default: throw metadata::ParseError{5, 0, "invalid method cache field load"};
        }
    }

    void cache_store(MethodCacheProgram::Field field, Item object, Item value) {
        using Field = MethodCacheProgram::Field;
        if (field >= Field::V1 && field <= Field::HashLength) {
            require(value.tag == Tag::Number && value.bits <= UINT32_MAX, "invalid hash field value");
            at(hash_field(field, object)) = value;
            return;
        }
        switch (field) {
        case Field::Data: case Field::Length: {
            auto& span = reference(object);
            require(span.tag == Tag::HashSpan && comparison, "invalid hash span receiver");
            if (field == Field::Data) span.address = byte_offset(value);
            else {
                require(span.address <= comparison->size && value.tag == Tag::Number &&
                        value.bits <= comparison->size - span.address, "invalid hash span length");
                span.bits = value.word();
            }
            break;
        }
        case Field::Seed:
            require(value.tag == Tag::Number && !cache_state.initialized, "invalid hash seed store");
            cache_state.seed = value.word();
            cache_state.initialized = true;
            break;
        case Field::VolatileValue:
            require(cache_state.taken, "unlocked method cache store");
            if (object.tag == Tag::CacheKey) {
                require(!cache_key(object).bits && method_instance(concrete(value, Tag::Method)),
                        "invalid method key publication");
                auto& table = method_table(object.address);
                require(table.values[object.word() - 1] == value.bits, "unpaired method cache slot");
                table.keys[object.word() - 1] = value.word();
            } else {
                require(concrete(object, Tag::CacheSlotAddress) == 1 &&
                        concrete(value, Tag::CacheStorage) == cache_state.allocated, "invalid cache publication");
                cache_state.current = value.word();
            }
            break;
        case Field::Keys: case Field::Values:
            require(cache_state.taken && concrete(object, Tag::CacheStorage) == cache_state.allocated &&
                    concrete(value, field == Field::Keys ? Tag::CacheKeys : Tag::CacheValues) == object.bits,
                    "invalid method cache array assignment");
            break;
        case Field::Count: {
            auto& table = method_table(concrete(object, Tag::CacheStorage));
            require(cache_state.taken && value.bits == table.count + 1 && value.bits <= table.keys.size(),
                    "invalid method cache count");
            table.count = value.word();
            break;
        }
        case Field::Flags: case Field::Attributes: case Field::Method:
        case Field::Cache: case Field::KeepAlive: case Field::Declaring: {
            const auto id = concrete(object, Tag::Method);
            require(id == cache_state.constructing && method_instance(id), "invalid generic method construction");
            const auto bit = 1u << (static_cast<uint32_t>(field) - static_cast<uint32_t>(Field::Method));
            require(!(cache_state.fields & bit), "duplicate method field initialization");
            const auto owner = method_owner({table_id(id), Tag::Record}).declaring_type;
            const auto token = method_definition(id);
            require((field == Field::Flags && value.word() == UINT32_MAX) ||
                    (field == Field::Attributes && value.bits == plan.image->methods.at((token & mask) - 1).flags) ||
                    (field == Field::Method && value.bits == table_id(id)) ||
                    (field == Field::Declaring && concrete(value, Tag::Type) == owner) ||
                    (field == Field::Cache && concrete(value, Tag::Cache) == owner) ||
                    (field == Field::KeepAlive && !value.bits), "incorrect generic method field");
            cache_state.fields |= bit;
            break;
        }
        default: throw metadata::ParseError{5, 0, "invalid method cache field store"};
        }
    }

    Item cache_constructor(const Method& target, const Inputs& args) {
        if (target.type == byte_span) {
            require(cache_program->value_hash && comparison && comparison->checked, "invalid hash span creation");
            slots.push_back({0, Tag::HashSpan, UINT32_MAX});
            return {slots.size() - 1, Tag::Address};
        }
        if (target.type == runtime_method) {
            cache_state.constructing = method_handle_id(args[1]);
            require(method_instance(cache_state.constructing) && !cache_state.fields,
                    "invalid generic method constructor");
            return {cache_state.constructing, Tag::Method};
        }
        if (target.type == names[CerStorage - MethodTable]) {
            require(cache_state.taken && cache_state.allocated < cache_state.tables.size(), "invalid method rehash");
            return {++cache_state.allocated, Tag::CacheStorage};
        }
        require(target.type == "System.Object", "invalid method cache allocation");
        return {1, Tag::Lock};
    }

    Item cache_il(const MethodCacheProgram::Code& body, const Inputs& args, uint32_t depth) {
        using Op = MethodCacheProgram::Op;
        if (depth > max_frames || depth > options.max_depth)
            throw metadata::ParseError{7, 0, "generic method cache depth"};
        auto& result = outcome.execution;
        const auto& method = *body.fn.method;
        if (options.on_enter) options.on_enter(options.user, method, depth);
        const auto base = static_cast<uint32_t>(slots.size());
        const auto locals = base + body.count;
        slots.insert(slots.end(), args.begin(), args.begin() + body.count);
        slots.resize(locals + method.local_count);
        std::array<Item, query_stack> stack{};
        uint32_t top = 0, resume = UINT32_MAX;
        const auto push = [&](Item item) {
            require(top < method.max_stack, "method cache stack overflow");
            stack[top++] = item;
        };
        const auto pop = [&]() {
            require(top, "method cache stack underflow");
            return stack[--top];
        };
        for (uint32_t pc = 0;;) {
            const auto& ins = body.fn.code.at(pc);
            const auto& site = body.sites.at(pc);
            result.method = &method;
            result.il_offset = ins.il;
            if (result.steps >= options.budget) throw metadata::ParseError{7, 0, "method cache step limit"};
            ++result.steps;
            const auto id = ins.operand;
            bool jump = false;
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: push(at(base + id)); break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: push(at(locals + id)); break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: at(locals + id) = pop(); break;
            case 0x0f: push({base + id, Tag::Address}); break;
            case 0x10: at(base + id) = pop(); break;
            case 0x12: push({locals + id, Tag::Address}); break;
            case 0x14: push({}); break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c:
            case 0x1d: case 0x1e: case 0x1f: case 0x20: push({id}); break;
            case 0x25: { const auto item = pop(); push(item); push(item); break; }
            case 0x26: pop(); break;
            case 0x28: case 0x6f: case 0x73: {
                const auto& child = *site.child;
                const auto& target = *child.fn.method;
                const auto action = child.spec->action;
                require(action != Op::Unavailable && action != Op::Virtual, "unavailable method cache branch");
                const auto ctor = ins.op == 0x73;
                Inputs inputs{};
                for (auto i = child.count; i > (ctor ? 1u : 0u); --i) inputs[i - 1] = pop();
                if (ctor) inputs[0] = cache_constructor(target, inputs);
                if (ins.op == 0x6f) require(inputs[0].bits, "invalid cache virtual receiver");
                Item value;
                if (action == Op::Query && child.query->declaration->action != Action::Managed) {
                    const auto operation = child.query->declaration->action;
                    require(cache_program->value_hash && (operation == Action::BoxTable ||
                            operation == Action::FieldBytes), "invalid hash service");
                    event(method, ins, target, "service");
                    value = service(operation, inputs);
                } else if (action == Op::IL || action == Op::Query) {
                    event(method, ins, target, "enter");
                    try {
                        value = action == Op::Query ? run(*child.query, inputs, depth + 1) :
                                                     cache_il(child, inputs, depth + 1);
                    } catch (const metadata::ParseError&) {
                        event(method, ins, target, "unwind");
                        throw;
                    }
                    event(method, ins, target, "return");
                } else {
                    event(method, ins, target, "service");
                    value = cache_service(action, inputs);
                }
                if (ctor) {
                    if (target.type == runtime_method)
                        require(cache_state.fields == CacheState::complete,
                                "incomplete generic method constructor");
                    push(target.type == byte_span ? reference(inputs[0]) : inputs[0]);
                } else if (child.returns) push(value);
                break;
            }
            case 0x2a: {
                const auto returned = body.returns ? pop() : Item{};
                require(!top && resume == UINT32_MAX, "invalid cache return");
                slots.resize(base);
                return returned;
            }
            case 0x2b: case 0x38: jump = true; break;
            case 0x2c: case 0x2d: case 0x3a: jump = (pop().bits != 0) == (ins.op != 0x2c); break;
            case 0x45: {
                const auto index = pop().word();
                if (index < ins.targets.size()) {
                    pc = ins.targets[index];
                    continue;
                }
                break;
            }
            case 0x2f: case 0x32: case 0x33: case 0x36: case 0x37: case 0x3f: {
                const auto right = pop();
                const auto left = pop();
                const bool less = (left.word() ^ 0x80000000u) < (right.word() ^ 0x80000000u);
                if (ins.op == 0x2f) jump = !less;
                if (ins.op == 0x32 || ins.op == 0x3f) jump = less;
                if (ins.op == 0x33) jump = left.bits != right.bits;
                if (ins.op == 0x36) jump = left.word() <= right.word();
                if (ins.op == 0x37) jump = left.word() < right.word();
                break;
            }
            case 0x47: case 0x4a: case 0x4c: case 0x4d: case 0x71: {
                const auto location = pop();
                if (location.tag == Tag::BoxBytes) {
                    const auto offset = byte_offset(location);
                    require(ins.op == 0x47 && offset < comparison->size, "invalid hash tail byte");
                    push({comparison->read(0, offset)});
                } else if (location.tag == Tag::MethodAddress) {
                    require(ins.op == 0x4d && method_instance(location.word()), "invalid method pointer");
                    push({table_id(location.word()), Tag::Wide});
                } else if (location.tag == Tag::PrimeData) {
                    const auto& data = cache_program->primes;
                    require(ins.op == 0x4a && location.address < data.size() / 4, "invalid prime table read");
                    const auto* p = data.data() + 4 * location.address;
                    push({uint32_t{p[0]} | (uint32_t{p[1]} << 8) | (uint32_t{p[2]} << 16) | (uint32_t{p[3]} << 24)});
                } else push(reference(location));
                break;
            }
            case 0x54: {
                const auto value = pop();
                const auto address = concrete(pop(), Tag::Address);
                require(cache_program->value_hash && value.tag == Tag::Number && value.bits <= UINT32_MAX,
                        "invalid hash accumulator word");
                at(address) = value;
                break;
            }
            case 0x52: {
                const auto value = pop();
                const auto address = concrete(pop(), Tag::Address);
                require(value.bits <= 1, "invalid cache lock flag");
                at(address) = value;
                break;
            }
            case 0x58: case 0x59: case 0x5a: case 0x5d: case 0x5e: case 0x5f: case 0x60:
            case 0x61: case 0x62: case 0x63: case 0x64: case 0xfe01: {
                const auto rhs = pop();
                const auto lhs = pop();
                const auto x = lhs.word();
                const auto y = rhs.word();
                if (ins.op == 0x58) push({x + y});
                if (ins.op == 0x59) push({x - y});
                if (ins.op == 0x5a) push({x * y});
                if (ins.op == 0x5e) {
                    require(y, "invalid hash queue divisor");
                    push({x % y});
                }
                if (ins.op == 0x5d) {
                    require(x <= INT32_MAX && y && y <= INT32_MAX, "invalid method hash remainder");
                    push({x % y});
                }
                if (ins.op == 0x5f) push({x & y});
                if (ins.op == 0x60) push({x | y});
                if (ins.op == 0x61) push({x ^ y});
                if (ins.op == 0x62) push({x << (y & 31u)});
                if (ins.op == 0x63) {
                    require(lhs.tag == Tag::Wide && y == 32, "invalid hash upper word");
                    push({lhs.bits >> 32});
                }
                if (ins.op == 0x64) push({x >> (y & 31u)});
                if (ins.op == 0xfe01) push({lhs.bits == rhs.bits});
                break;
            }
            case 0x66: push({pop().word() ^ UINT32_MAX}); break;
            case 0x69: push({pop().word()}); break;
            case 0x6a: push({pop().bits, Tag::Wide}); break;
            case 0xd3: case 0xe0: break;
            case 0x75: {
                const auto object = pop();
                require(!object.bits || object.tag == Tag::Method, "invalid method hash object");
                push(site.literal ? object : Item{});
                break;
            }
            case 0x7b: case 0x7c: push(cache_field(site.field, pop(), ins.op == 0x7c)); break;
            case 0x7d: { const auto value = pop(); cache_store(site.field, pop(), value); break; }
            case 0x7e: case 0x7f:
                if (site.field == MethodCacheProgram::Field::Seed && !cache_state.initialized) {
                    if (cache_program->value_hash) {
                        // One seed for the inspected CoreLib across invocations and
                        // contexts. Only the completed scalar survives initialization.
                        static const uint32_t seed = [&] {
                            const auto& init = *cache_program->initializer;
                            event(method, ins, *init.fn.method, "enter");
                            try {
                                cache_il(init, {}, depth + 1);
                                require(cache_state.initialized, "incomplete value hash seed");
                            } catch (...) {
                                event(method, ins, *init.fn.method, "unwind");
                                throw;
                            }
                            event(method, ins, *init.fn.method, "return");
                            return cache_state.seed;
                        }();
                        cache_state.seed = seed;
                        cache_state.initialized = true;
                    } else cache_il(*cache_program->initializer, {}, depth + 1);
                }
                push(cache_field(site.field, {}, ins.op == 0x7f));
                break;
            case 0x80: cache_store(site.field, {}, pop()); break;
            case 0x8c:
                if (method.type == "System.HashCode") push({uint64_t{pop().word()} + 1, Tag::BoxedScalar});
                else require(top && (!stack[top - 1].bits || stack[top - 1].tag == Tag::Method ||
                             stack[top - 1].tag == Tag::CacheStorage), "invalid method cache boxing");
                break;
            case 0x8d: {
                const auto size = pop().bits;
                if (!size || size > 8192) throw metadata::ParseError{7, 0, "method cache array limit"};
                const auto owner = concrete(at(base), Tag::CacheStorage);
                auto& table = method_table(owner);
                auto& items = site.literal ? table.values : table.keys;
                require(cache_state.taken && items.empty(), "duplicate cache array");
                items.resize(static_cast<size_t>(size));
                push({owner, site.literal ? Tag::CacheValues : Tag::CacheKeys});
                break;
            }
            case 0x8e: push({method_table(concrete(pop(), Tag::CacheKeys)).keys.size()}); break;
            case 0x8f: case 0xa3: case 0xa4: {
                const auto value = ins.op == 0xa4 ? pop() : Item{};
                const auto index = pop().word();
                const auto slot = concrete(pop(), site.literal ? Tag::CacheValues : Tag::CacheKeys);
                auto& table = method_table(slot);
                auto& data = site.literal ? table.values : table.keys;
                require(index < data.size(), "invalid cache array index");
                if (ins.op == 0x8f) {
                    require(!site.literal, "invalid method cache key slot");
                    push({index + 1u, Tag::CacheKey, slot});
                } else if (ins.op == 0xa4) {
                    require(site.literal && cache_state.taken && !data[index] &&
                            method_instance(concrete(value, Tag::Method)), "invalid cache value");
                    data[index] = value.word();
                } else push({data[index], Tag::Method});
                break;
            }
            case 0xd0: push({1, Tag::Record}); break;
            case 0xde:
                require(resume == UINT32_MAX && !top, "invalid method cache leave state");
                resume = ins.target;
                pc = body.fn.handlers.front().handler;
                continue;
            case 0xdc:
                require(resume != UINT32_MAX && !top, "invalid cache finally continuation");
                pc = resume;
                resume = UINT32_MAX;
                continue;
            case 0xfe15:
                if (site.literal && method.type == "System.ValueType") {
                    const auto target = concrete(pop(), Tag::Address);
                    const auto first = slots.size();
                    slots.resize(first + 8);
                    at(target) = {first, Tag::HashAccumulator};
                } else reference(pop()) = {};
                break;
            default: throw metadata::ParseError{5, 0, "unexpected method cache instruction"};
            }
            pc = jump ? ins.target : pc + 1;
        }
    }

    Item cache_call(const Method& target, const Inputs& inputs, uint32_t depth) {
        const auto id = method_handle_id(inputs[1]);
        require(method_instance(id) && !cache_state.current &&
                method_owner(inputs[1]).declaring_type == concrete(inputs[0], Tag::Cache),
                "incorrect method cache context");
        if (!catalog.table.keys.empty()) {
            cache_state.tables[0] = catalog.table;
            cache_state.current = cache_state.allocated = 1;
        }
        cache_state.seed = catalog.seed;
        cache_state.initialized = catalog.initialized;
        cache_state.has_lock = catalog.has_lock;
        const auto& code = cache_program->methods.at(target.token);
        const auto output = cache_il(code, inputs, depth);
        require(concrete(output, Tag::Method) == id && !cache_state.taken && cache_state.current &&
                cache_state.fields == CacheState::complete && cache_state.initialized, "invalid cached method result");
        return output;
    }
