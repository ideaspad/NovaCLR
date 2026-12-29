    // Only the ConstructName VM import builds a name. The argument order,
    // interpolation, and choice of resource string belong to the CoreLib IL.
    std::u16string display_name(uint32_t id, uint32_t depth = 0) {
        if (depth >= 16) throw metadata::ParseError{7, 0, "generic name depth"};
        const auto decode_name = [](std::string_view raw) {
            if (raw.empty() || raw.size() > 1024)
                throw metadata::ParseError{5, 0, "invalid diagnostic type name"};
            return decode_io_text(shared_utf8_encoding(), std::vector<uint8_t>(raw.begin(), raw.end()), true);
        };
        if (id == static_cast<uint32_t>(Kind::VoidType)) return u"System.Void";
        if (const auto* p = parameter(id)) {
            const auto* source = module_image(p->module);
            const metadata::PeView pe(source->bytes);
            const metadata::Tables t(pe);
            return decode_name(t.string(t.get(42, p->token & mask, 3)));
        }
        if (const auto item = array_element(id)) {
            require(!registered_rank(id) || registered_rank(id) == 1, "unsupported array display rank");
            return display_name(item, depth + 1) + u"[]";
        }
        for (const auto& item : array_identities) {
            if (static_cast<uint32_t>(item.element_kind) == id)
                return decode_name(item.name.substr(0, item.name.size() - 2));
        }
        const auto definition_id = definition(id);
        const auto owner = definition_id ? definition_id : id;
        const auto* record = registered(owner);
        const auto* source = module_image(module(owner));
        const auto token = owner == nullable_definition_id ? nullable_owner :
                           record ? record->metadata_owner : owner;
        require(source && (token >> 24) == 2, "unavailable name metadata");
        const metadata::PeView pe(source->bytes);
        const metadata::Tables t(pe);
        const auto row = token & mask;
        require(row && row <= t.count(2), "invalid generic type name owner");
        const auto space = t.string(t.get(2, row, 2));
        std::u16string name;
        if ((t.get(2, row, 0) & 7u) >= 2u) {
            // A nested type's name includes all declaring types but its
            // instantiation includes the outer arguments only once.
            uint32_t enclosing = row;
            for (uint32_t nesting = 0; (t.get(2, enclosing, 0) & 7u) >= 2u; ++nesting) {
                require(nesting < 16, "invalid nested name hierarchy");
                uint32_t outer = 0;
                for (uint32_t i = 1; i <= t.count(41); ++i)
                    if (t.get(41, i, 0) == enclosing) {
                        require(!outer, "ambiguous nested type");
                        outer = t.get(41, i, 1);
                    }
                require(outer && outer <= t.count(2), "missing nested owner");
                name = decode_name(t.string(t.get(2, outer, 1))) + u"+" + name;
                enclosing = outer;
            }
            const auto ns = t.string(t.get(2, enclosing, 2));
            if (!ns.empty()) name = decode_name(ns) + u"." + name;
        } else if (!space.empty()) name = decode_name(space) + u".";
        name += decode_name(t.string(t.get(2, row, 1)));
        if (definition_id) {
            const auto arguments = instantiation(id);
            name += u"[";
            for (size_t n = 0; n < arguments.size(); ++n) {
                if (n) name += u",";
                name += display_name(arguments[n], depth + 1);
                if (name.size() > 2048) throw metadata::ParseError{7, 0, "generic name length"};
            }
            name += u"]";
        }
        return name;
    }

    struct Slice {
        Item location;
        uint32_t length = 0;
    };
    struct FormatState {
        std::vector<Slice> spans;
        std::vector<char16_t> scratch;
        std::map<uint32_t,Item> cache;
        uint32_t writable = 0, chars = 0, position = 0;
        // A member display runs inside AppendFormatHelper. Its nested
        // builder owns a real pooled char[] instead of the caller's localloc.
        Chars* heap = nullptr;
        uint32_t owner = 0;
        std::u16string_view data() const {
            return heap ? heap->array(owner) : std::u16string_view(scratch.data(), scratch.size());
        }
    } format{};
    bool display_private_types = false;
    std::function<Item(const Method&, const Instruction&, Item, uint32_t)> display_receiver{};
    std::function<Item(const Method&, const Inputs&, uint32_t)> signed_formatter{};
    std::function<void(const Method&, uint32_t)> dispose_buffer{};

    Slice& slice(Item value) {
        require(value.tag == Tag::Span && value.bits && value.bits < format.spans.size(), "invalid formatting span");
        return format.spans[value.word()];
    }
    Item span(Item location, uint32_t size) {
        if (format.spans.empty()) format.spans.push_back({});
        if (format.spans.size() >= 256) throw metadata::ParseError{7, 0, "format span limit"};
        format.spans.push_back({location, size});
        return {format.spans.size() - 1, Tag::Span};
    }
    uint32_t extent(Item item) const {
        switch (item.tag) {
        case Tag::ObjectRef: return item.bits == 1 ? static_cast<uint32_t>(objects.size()) * 8 : 8u;
        case Tag::DataRef:
            require(item.bits == 1 || item.bits == 2, "invalid static table");
            return static_cast<uint32_t>(item.bits == 1 ? diagnostics->digits.size() : diagnostics->logarithms.size());
        case Tag::ByteText: case Tag::TextRef:
            require(item.bits && item.bits < strings.size(), "invalid string buffer");
            return static_cast<uint32_t>(strings[item.word()].size()) * 2;
        case Tag::Buffer: return static_cast<uint32_t>(format.data().size()) * 2;
        default: throw metadata::ParseError{5, 0, "invalid formatting buffer"};
        }
    }
    Item advance(Item item, uint64_t distance) const {
        const auto limit = extent(item);
        require(item.address <= limit && distance <= limit - item.address, "format address out of range");
        item.address += static_cast<uint32_t>(distance);
        return item;
    }
    uint32_t width(Item item) const {
        if (item.tag == Tag::ObjectRef || (item.tag == Tag::DataRef && item.bits == 1)) return 8;
        if (item.tag == Tag::DataRef || item.tag == Tag::ByteText) return 1;
        return 2;
    }
    uint64_t load_unit(Item item, uint32_t size) const {
        advance(item, size);
        require(width(item) == size && !(item.address % size), "invalid diagnostic load width");
        if (item.tag == Tag::Buffer) return format.data().at(item.address / 2);
        if (item.tag == Tag::TextRef) return strings.at(item.word()).at(item.address / 2);
        require(item.tag == Tag::DataRef, "invalid numeric table load");
        const auto& data = item.bits == 1 ? diagnostics->digits : diagnostics->logarithms;
        uint64_t result = 0;
        for (uint32_t i = 0; i < size; ++i) result |= static_cast<uint64_t>(data.at(item.address + i)) << (8 * i);
        return result;
    }
    void store_unit(Item pointer, uint64_t value) {
        advance(pointer, 2);
        require(!(pointer.address & 1) && value <= 0xffff, "invalid diagnostic character");
        if (pointer.tag == Tag::Buffer && format.heap)
            format.heap->write(format.owner, pointer.address / 2, static_cast<char16_t>(value));
        else if (pointer.tag == Tag::Buffer) format.scratch.at(pointer.address / 2) = static_cast<char16_t>(value);
        else {
            require(pointer.tag == Tag::TextRef && pointer.bits == format.writable, "write to immutable text");
            strings.at(pointer.word()).at(pointer.address / 2) = static_cast<char16_t>(value);
        }
    }

    Item format_service(DiagnosticProgram::Op action, const Inputs& a) {
        using Op = DiagnosticProgram::Op;
        switch (action) {
        case Op::Allocate: {
            require(native_id(a[0]) == static_cast<uint32_t>(Kind::String) && a[1].bits && a[1].bits <= 64,
                    "invalid numeric string allocation");
            const auto result = text(std::u16string(a[1].word(), 0));
            format.writable = result.word();
            return result;
        }
        case Op::NewString: {
            const auto source = slice(a[1]);
            require(source.location.tag == Tag::Buffer && source.length <= format.data().size(),
                    "invalid format string buffer");
            advance(source.location, 2 * source.length);
            return text(std::u16string(format.data().substr(source.location.address / 2, source.length)));
        }
        case Op::SpanData:
            require(a[0].tag == Tag::DataRef && a[0].bits == 1 && diagnostics->digits.size() == 256,
                    "invalid formatting table handle");
            return span(a[0], 32);
        case Op::AsRef: {
            if (a[0].tag == Tag::ObjectRef) {
                advance(a[0], 8);
                return a[0];
            }
            if (a[0].tag == Tag::Address && reference(a[0]).tag == Tag::Objects) return a[0];
            // ReadOnlySpan<object>(ref object) borrows the caller's argument
            // slot until String.FormatHelper returns. It owns no array.
            const auto slot = concrete(a[0], Tag::Address);
            require(slot > 1 && (at(slot).tag == Tag::Type || at(slot).tag == Tag::Method),
                    "invalid diagnostic argument slot");
            return {slot, Tag::ObjectRef};
        }
        case Op::As:
            if (a[0].tag == Tag::Address && reference(a[0]).tag == Tag::Objects) {
                require(objects.size() == 2, "invalid inline object buffer");
                return {1, Tag::ObjectRef};
            }
            extent(a[0]);
            return a[0];
        case Op::Add: return advance(a[0], static_cast<uint64_t>(width(a[0])) * a[1].word());
        case Op::ArrayData:
            require(a[0].tag == Tag::Objects && a[0].bits == 1, "invalid formatting array");
            return {1, Tag::ObjectRef};
        case Op::BitCast:
            require(a[0].tag == Tag::Number && a[0].bits <= 0xffff, "invalid 16-bit cast");
            return a[0];
        case Op::Equatable: return {1};  // The only admitted search specialization is Char.
        case Op::References: // Span<char> and Memmove<char>
        case Op::NoIsa:
        case Op::NoVector: return {};
        case Op::CopyBlock: {
            require(((a[0].tag == Tag::TextRef && a[0].bits == format.writable) ||
                     (a[0].tag == Tag::Buffer && a[0].bits == 1)) &&
                    a[1].tag == Tag::ByteText && a[2].bits == 4, "invalid decimal digit transfer");
            auto source = a[1];
            source.tag = Tag::TextRef;
            for (uint32_t i = 0; i < 4; i += 2)
                store_unit(advance(a[0], i), load_unit(advance(source, i), 2));
            return {};
        }
        case Op::Memmove: {
            const auto length = a[2].bits;
            require(!(length & 1) && a[0].tag == Tag::Buffer && a[1].tag == Tag::TextRef,
                    "invalid diagnostic memory transfer");
            advance(a[0], length);
            advance(a[1], length);
            for (uint32_t i = 0; i < length; i += 2)
                store_unit(advance(a[0], i), load_unit(advance(a[1], i), 2));
            return {};
        }
        default: throw metadata::ParseError{5, 0, "unknown diagnostic VM operation"};
        }
    }

Item format_il(const DiagnosticProgram::Code& body, const Inputs& args, uint32_t depth) {
        using Field = DiagnosticProgram::Field;
        using Op = DiagnosticProgram::Op;
        if (depth > options.max_depth || depth > (display_receiver ? 24u : max_frames))
            throw metadata::ParseError{7, 0, "diagnostic call depth"};
        auto& result = outcome.execution;
        const auto& method = *body.fn.method;
        if (options.on_enter) options.on_enter(options.user, method, depth);
        const auto base = static_cast<uint32_t>(slots.size());
        const auto locals = base + body.count;
        slots.insert(slots.end(), args.begin(), args.begin() + body.count);
        slots.resize(locals + method.local_count);
        std::array<Item, 12> stack{};
        uint32_t top = 0;
        const auto push = [&](Item value) {
            require(top < method.max_stack, "diagnostic stack overflow");
            stack[top++] = value;
        };
        const auto pop = [&]() {
            require(top, "diagnostic stack underflow");
            return stack[--top];
        };
        for (uint32_t pc = 0;;) {
            require(pc < body.fn.code.size(), "invalid diagnostic branch");
            const auto& ins = body.fn.code[pc];
            const auto& site = body.sites[pc];
            result.method = &method;
            result.il_offset = ins.il;
            if (result.steps >= options.budget) throw metadata::ParseError{7, 0, "diagnostic step limit"};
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
                require(site.child || site.query, "unsupported diagnostic call");
                Inputs inputs{};
                const auto ctor = ins.op == 0x73;
                const auto count = site.child ? site.child->count : static_cast<uint32_t>(site.query->arguments.size());
                require(count <= inputs.size() && (!ctor || count), "invalid diagnostic argument count");
                for (uint32_t i = count; i > (ctor ? 1u : 0u); --i) inputs[i - 1] = pop();
                const auto storage = static_cast<uint32_t>(slots.size());
                if (ctor) {
                    slots.push_back({0, Tag::Record});
                    inputs[0] = {storage, Tag::Address};
                }
                if (ins.op == 0x6f) require(inputs[0].bits, "null diagnostic receiver");
                const auto* query = site.query;
                if (site.runtime_string) {
                    // Constraint arguments are local RuntimeTypes. Only private loader
                    // types need the search engine's handles for their display.
                    if (display_receiver && (inputs[0].tag == Tag::MethodInfo ||
                        (inputs[0].tag == Tag::Type && display_private_types))) {
                        push(display_receiver(method, ins, inputs[0], depth));
                        break;
                    }
                    if (inputs[0].tag == Tag::Type) query = site.runtime_string;
                    else require(inputs[0].tag == Tag::Text, "unsupported formatting receiver");
                }
                const auto& target = query ? *query->fn.method : *site.child->fn.method;
                const auto action = query ? Op::IL : site.child->spec->action;
                Item returned;
                if (action == Op::IL) {
                    event(method, ins, target, "enter");
                    try {
                        if (signed_formatter && inputs[0].tag == Tag::BoxedScalar &&
                            target.type == "System.Int32" && target.name == "TryFormat") {
                            returned = signed_formatter(target, inputs, depth + 1);
                        } else if (format.heap && target.type == "System.Text.ValueStringBuilder" && target.name == "Dispose") {
                            require(dispose_buffer && reference(inputs[0]).tag == Tag::Builder, "invalid buffer owner");
                            dispose_buffer(target, depth + 1);
                            reference(inputs[0]) = {};
                        } else returned = query ? run(*query, inputs, depth + 1) :
                                                 format_il(*site.child, inputs, depth + 1);
                    } catch (...) {
                        event(method, ins, target, "unwind");
                        throw;
                    }
                    event(method, ins, target, "return");
                } else {
                    event(method, ins, target, "service");
                    returned = format_service(action, inputs);
                    if (action == Op::As && method.type == "System.Runtime.InteropServices.MemoryMarshal" &&
                        method.name == "AsBytes") {
                        require(returned.tag == Tag::TextRef, "invalid byte span source");
                        returned.tag = Tag::ByteText;
                    }
                }
                if (ctor) {
                    push(action == Op::NewString ? returned : at(storage));
                    slots.resize(storage);
                } else if (query ? query->result != Group::Void : site.child->returns) push(returned);
                break;
            }
            case 0x2a: {
                const auto returned = body.returns ? pop() : Item{};
                require(!top, "unbalanced diagnostic return");
                slots.resize(base);
                return returned;
            }
            case 0x2b: case 0x38: jump = true; break;
            case 0x2c: case 0x2d: case 0x39: case 0x3a:
                jump = (pop().bits != 0) == (ins.op == 0x2d || ins.op == 0x3a);
                break;
            case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33:
            case 0x34: case 0x35: case 0x36: case 0x37: case 0x3b: case 0x3c:
            case 0x3d: case 0x3e: case 0x3f: case 0x40: case 0x41: case 0x42:
            case 0x43: case 0x44: case 0xfe01: {
                const auto right = pop();
                const auto left = pop();
                const auto x = static_cast<int32_t>(left.word()), y = static_cast<int32_t>(right.word());
                const auto op = ins.op >= 0x3b && ins.op <= 0x44 ? ins.op - 13 : ins.op;
                if (op == 0xfe01) push({left.bits == right.bits});
                else if (op == 0x2e) jump = left.bits == right.bits;
                else if (op == 0x2f) jump = x >= y;
                else if (op == 0x30) jump = x > y;
                else if (op == 0x31) jump = x <= y;
                else if (op == 0x32) jump = x < y;
                else if (op == 0x33) jump = left.bits != right.bits;
                else if (op == 0x34) jump = left.bits >= right.bits;
                else if (op == 0x35) jump = left.bits > right.bits;
                else if (op == 0x36) jump = left.bits <= right.bits;
                else jump = left.bits < right.bits;
                break;
            }
            case 0x47: case 0x49: case 0x4c: case 0x71:
                push({load_unit(pop(), ins.op == 0x47 ? 1u : ins.op == 0x4c ? 8u : 2u),
                      ins.op == 0x4c ? Tag::Wide : Tag::Number});
                break;
            case 0x4a: {
                if (method.type == "System.Int32" && method.name == "TryFormat") {
                    const auto value = concrete(pop(), Tag::BoxedCount);
                    require(value && value <= 65, "invalid boxed count");
                    push({value - 1u});
                    break;
                }
                const auto slot = reference(pop());
                require(slot.tag == Tag::Number, "invalid scalar formatting slot");
                push({slot.word()});
                break;
            }
            case 0x50: {
                const auto source = pop();
                require(source.tag == Tag::ObjectRef && !(source.address % 8), "invalid format argument address");
                advance(source, 8);
                push(source.bits == 1 ? objects.at(source.address / 8) : at(source.word()));
                break;
            }
            case 0x51: {
                const auto value = pop();
                const auto slot = pop();
                require(method.type == "System.TwoObjects" && slot.tag == Tag::ObjectRef && slot.bits == 1 &&
                        !(slot.address % 8) && value.tag == Tag::BoxedCount, "invalid inline object write");
                advance(slot, 8);
                objects.at(slot.address / 8) = value;
                break;
            }
            case 0x53: case 0x81: {
                const auto value = pop();
                store_unit(pop(), value.bits);
                break;
            }
            case 0x54: {
                const auto value = pop();
                require(value.tag == Tag::Number, "invalid format index");
                reference(pop()) = value;
                break;
            }
            case 0x58: case 0x59: case 0x5a: case 0x60: case 0x61: case 0x63: case 0x64: {
                const auto right = pop();
                auto left = pop();
                if (left.tag == Tag::TextRef || left.tag == Tag::Buffer) {
                    require(right.bits < 0x10000 && (ins.op == 0x58 || ins.op == 0x59), "invalid string offset");
                    if (ins.op == 0x58) left = advance(left, right.bits);
                    else {
                        require(left.address >= right.bits, "diagnostic address underflow");
                        left.address -= right.word();
                    }
                } else {
                    require((left.tag == Tag::Number || left.tag == Tag::Wide) &&
                            (right.tag == Tag::Number || right.tag == Tag::Wide), "invalid diagnostic arithmetic");
                    if (ins.op == 0x58) left.bits += right.bits;
                    else if (ins.op == 0x59) left.bits -= right.bits;
                    else if (ins.op == 0x5a) left.bits *= right.bits;
                    else if (ins.op == 0x60) left.bits |= right.bits;
                    else if (ins.op == 0x61) left.bits ^= right.bits;
                    else {
                        const auto count = right.word() & (left.tag == Tag::Wide ? 63u : 31u);
                        if (ins.op == 0x63 && left.tag == Tag::Wide)
                            left.bits = static_cast<uint64_t>(static_cast<int64_t>(left.bits) >> count);
                        else left.bits >>= count;
                    }
                    if (left.tag == Tag::Number) left.bits = left.word();
                }
                push(left);
                break;
            }
            case 0xd8: {
                const auto factor = static_cast<int32_t>(pop().word());
                const auto length = static_cast<int32_t>(pop().word());
                const auto product = static_cast<int64_t>(factor) * length;
                require(product >= 0 && product <= INT32_MAX, "invalid byte span size");
                push({static_cast<uint32_t>(product)});
                break;
            }
            case 0x69: push({pop().word()}); break;
            case 0x6e: push({pop().word(), Tag::Wide}); break;
            case 0xd1: push({pop().word() & 0xffffu}); break;
            case 0xd3: case 0xe0: break;
            case 0x72: push(text(site.text)); break;
            case 0x74:
                require(!pop().bits, "custom formatting unavailable");
                push({});
                break;
            case 0x75: {
                const auto obj = pop();
                if ((obj.tag == Tag::BoxedCount || (signed_formatter && obj.tag == Tag::BoxedScalar)) && site.literal) {
                    push(obj);
                    break;
                }
                // RuntimeType, RuntimeMethodInfo, RuntimeConstructorInfo and
                // String implement neither of these two formatting interfaces.
                require(obj.tag == Tag::Type || obj.tag == Tag::Text ||
                        (display_receiver && obj.tag == Tag::MethodInfo) || !obj.bits, "unknown format argument");
                push({});
                break;
            }
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: {
                const auto writing = ins.op == 0x7d;
                const auto value = writing ? pop() : Item{};
                const auto receiver = ins.op == 0x7e ? Item{} : pop();
                switch (site.field) {
                case Field::UsingKeys:
                    require(ins.op == 0x7e, "invalid resource switch load");
                    push({}); // No host AppContext switch overrides.
                    break;
                case Field::NumberCache:
                    require(ins.op == 0x7e, "invalid small number cache load");
                    push({1, Tag::NumberCache});
                    break;
                case Field::FirstChar:
                    require(ins.op == 0x7c, "invalid string reference");
                    push({concrete(receiver, Tag::Text), Tag::TextRef});
                    break;
                case Field::Length:
                    require(ins.op == 0x7b, "invalid diagnostic string length");
                    push({string(receiver).size()});
                    break;
                case Field::Reference: case Field::Count: {
                    auto& record = reference(receiver);
                    if (writing) {
                        if (site.field == Field::Reference) {
                            extent(value);
                            record = span(value, 0);
                        } else {
                            auto& target = slice(record);
                            require(value.tag == Tag::Number && value.bits <= 4096, "invalid format span count");
                            advance(target.location, value.bits * width(target.location));
                            target.length = value.word();
                        }
                    } else {
                        require(ins.op == 0x7b, "invalid formatting span access");
                        if (site.field == Field::Count && record.tag == Tag::Number && !record.bits) {
                            push({});
                            break;
                        }
                        const auto& part = slice(record);
                        push(site.field == Field::Reference ? part.location : Item{part.length});
                    }
                    break;
                }
                case Field::Array: {
                    auto& state = reference(receiver);
                    if (writing) {
                        require(!value.bits && format.chars && !at(format.chars).bits, "diagnostic scratch pool unavailable");
                        state = {1, Tag::Builder};
                    } else {
                        require(state.tag == Tag::Builder, "invalid builder disposal");
                        push({});
                    }
                    break;
                }
                case Field::Chars:
                    require(reference(receiver).tag == Tag::Builder && format.chars, "invalid builder characters");
                    if (writing) {
                        require(slice(value).location.tag == Tag::Buffer, "invalid diagnostic buffer");
                        at(format.chars) = value;
                    } else if (ins.op == 0x7c) push({format.chars, Tag::Address});
                    else push(at(format.chars));
                    break;
                case Field::Position:
                    require(reference(receiver).tag == Tag::Builder, "uninitialized builder position");
                    if (writing) {
                        require(value.tag == Tag::Number && value.bits <= format.data().size(),
                                "invalid diagnostic position");
                        format.position = value.word();
                    } else push({format.position});
                    break;
                default: throw metadata::ParseError{5, 0, "invalid format field"};
                }
                break;
            }
            case 0x7f: push({2, Tag::DataRef}); break;
            case 0x8e:
                require(pop().tag == Tag::Objects, "invalid formatting array length");
                push({objects.size()});
                break;
            case 0x9a: {
                const auto index = pop();
                require(pop().tag == Tag::NumberCache && index.bits < 64, "invalid number cache read");
                push(format.cache[index.word()]);
                break;
            }
            case 0xa2: {
                const auto value = pop();
                const auto index = pop();
                require(pop().tag == Tag::NumberCache && index.bits < 64 &&
                        value.tag == Tag::Text && value.bits == format.writable, "invalid number cache write");
                format.cache[index.word()] = value;
                format.writable = 0;
                break;
            }
            case 0xd0:
                if (site.literal) push({site.literal, Tag::Record});
                else {
                    require(method.type == "System.Buffers.Text.FormattingHelpers" && method.name == "CountDigits",
                            "unsupported diagnostic type token");
                    push({1, Tag::DataRef});
                }
                break;
            case 0xfe0f: {
                const auto count = pop();
                require(!top && count.bits && count.bits <= 8192 && !(count.word() & 1) && format.scratch.empty(),
                        "invalid formatting stack allocation");
                format.scratch.resize(count.word() / 2);
                format.chars = static_cast<uint32_t>(slots.size());
                slots.push_back({});
                push({1, Tag::Buffer});
                break;
            }
            case 0xfe15:
                if (method.type == "System.TwoObjects") {
                    require(objects.empty(), "overlapping inline object buffers");
                    objects.resize(2);
                    reference(pop()) = {1, Tag::Objects};
                } else reference(pop()) = {};
                break;
            case 0xfe1c: push({2}); break; // Char and Int16, checked at the constructing MethodSpec
            default: throw metadata::ParseError{5, 0, "unsupported diagnostic instruction"};
            }
            pc = jump ? ins.target : pc + 1;
        }
    }
