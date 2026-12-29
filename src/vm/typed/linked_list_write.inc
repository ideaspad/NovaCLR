// Included by linked_list_item.cpp. Reuse the receiver, MethodDef validation,
// ThrowHelper graph and failure accounting of the read-only indexer.
void LinkedListItem::bind_write(const Module& core) {
    const auto& t = core.tables;
    const auto& method = target();
    const Instruction* fault = nullptr;
    for (const auto& ins : body_.code) {
        require(!ins.constraint && !ins.tail && !ins.alignment && !ins.read_only && !ins.is_volatile,
                "unexpected list writer prefix");
        if (ins.op == 0x7b && linked_list_load(core, method, ins.il, LinkedField::ListSize)) {
            require(!size_field_ || size_field_ == ins.operand, "ambiguous list size");
            size_field_ = ins.operand;
        }
    }
    require(size_field_, "missing list instance projection");
    const auto parent = t.get(10, size_field_ & mask, 0);
    for (const auto& ins : body_.code) {
        if (ins.op == 0x7b || ins.op == 0x7d) {
            const auto row = ins.operand & mask;
            require(ins.operand >> 24 == 10 && row && row <= t.count(10) && t.get(10, row, 0) == parent,
                    "wrong list field owner");
            if (ins.operand == size_field_) continue;
            if (array_field(core, ins.operand, size_field_)) {
                require(ins.op == 0x7b && (!items_field_ || items_field_ == ins.operand), "wrong list array use");
                items_field_ = ins.operand;
            } else {
                const auto blob = t.blob(t.get(10, row, 2));
                const auto& bytes = core.image.bytes;
                require(t.string(t.get(10, row, 1)) == "_version" && blob.size == 2 &&
                        bytes[blob.offset] == 6 && bytes[blob.offset + 1] == 8 &&
                        (!version_field_ || version_field_ == ins.operand), "wrong list version field");
                version_field_ = ins.operand;
            }
        } else if (ins.op == 0xa4 || ins.op == 0xfe15) {
            require(variable(metadata::read_type_spec(core.pe, t, ins.operand, {1, 0}).type),
                    "wrong list mutation element");
        } else if (ins.op == 0x28 && ins.operand >> 24 == 43) {
            const auto spec = metadata::read_method_spec(core.pe, t, ins.operand, {1, 0});
            const auto& query = definition(core, spec.method_token);
            const auto owner = core.owners.at(query.token);
            const auto& cls = core.classes.at(owner);
            const auto sig = metadata::MethodSignatureReader(core.pe, t).read(query.token);
            require(!query_ && spec.arguments.size() == 1 && variable(spec.arguments.front()) &&
                    !cls.enclosing && !cls.generic && cls.attributes == 0x100181 &&
                    t.string(t.get(2, owner & mask, 1)) == "RuntimeHelpers" &&
                    t.string(t.get(2, owner & mask, 2)) == "System.Runtime.CompilerServices" &&
                    query.name == "IsReferenceOrContainsReferences" && query.flags == 0x96 &&
                    linked_static_body(query) && !query.impl_flags && !query.parameter_count &&
                    sig.generic_arity == 1 && sig.signature.calling_convention == 0x10 &&
                    sig.signature.children.size() == 1 && sig.signature.children.front().kind == E::Boolean,
                    "unsupported list layout query");
            metadata::TypeNode integer;
            integer.kind = E::I4;
            metadata::validate_generic_constraints(core.pe, t, query.token, {integer});
            require(query_reference_layout(core, integer, has_references_) && !has_references_,
                    "unsupported list element layout");
            query_ = &query;
            query_spec_ = ins.operand;
        } else if (ins.op == 0x28) {
            const auto& callee = definition(core, ins.operand);
            const auto owner = core.owners.at(callee.token);
            if (!Run::system_type(core, owner, "Array")) {
                require(!helper_ && access_ != Access::Clear, "unexpected list helper");
                helper_ = &helper(core, ins.operand);
                fault = &ins;
                continue;
            }
            const auto sig = metadata::MethodSignatureReader(core.pe, t).read(callee.token);
            const auto& args = sig.signature.children;
            require(linked_static_body(callee) && callee.flags == 0x96 && !sig.generic_arity &&
                    !sig.signature.calling_convention && args.size() >= 4 && args[0].kind == E::Void &&
                    args[1].kind == E::Class && args[1].type_token == owner && args[2].kind == E::I4,
                    "unsupported list array service");
            if (access_ == Access::Clear) {
                require(callee.name == "Clear" && args.size() == 4 && args[3].kind == E::I4,
                        "wrong array clear declaration");
            } else {
                require(access_ == Access::Remove && !copy_ && callee.name == "Copy" && args.size() == 6 &&
                        args[3].kind == E::Class && args[3].type_token == owner &&
                        args[4].kind == E::I4 && args[5].kind == E::I4, "wrong array move declaration");
                copy_ = &callee;
                array_move_ = std::make_shared<ArrayMove>(core, method, ins, callee);
            }
        }
    }
    require(version_field_ && items_field_ && (fault != nullptr) == (access_ != Access::Clear) &&
            (query_ != nullptr) == (access_ != Access::Set) && (copy_ != nullptr) == (access_ == Access::Remove),
            "incomplete list writer dependencies");
    const interp::Options options;
    if (fault) {
        interp::Result checked;
        Run{*this, &core, this, checked, options, nullptr}.call(method, *fault, Throw, 1, {}, {});
        require(checked.status == 6 && checked.method == helper_ && services_[0] && services_[1] &&
                std::all_of(functions_.begin(), functions_.begin() + NullThrow,
                            [](const auto& fn) { return fn.method; }),
                "incomplete list writer exception graph");
        write(nullptr, 0, 0, 0, Path::Invalid, options, nullptr);
    }
    write(nullptr, 0, 0, 0, Path::Tail, options, nullptr);
    if (access_ == Access::Remove) write(nullptr, 0, 0, 0, Path::Shift, options, nullptr);
}

interp::Result LinkedListItem::execute_write(IntLists& lists, uint32_t receiver, int32_t index, int32_t value,
                                             const interp::Options& options, Trace* trace) const {
    return execute_write_value(lists, receiver, index, static_cast<uint32_t>(value), options, trace);
}

interp::Result LinkedListItem::execute_write_value(IntLists& lists, uint32_t receiver, int32_t index, uint64_t value,
                                                   const interp::Options& options, Trace* trace) const {
    if (trace) {
        trace->used = 0;
        if (array_move_) trace->extra.resize(40 - trace->events.size());
    }
    if (insertion_) {
        require(element_ == 8, "invalid list insertion element");
        return insertion_->execute(*this, lists, receiver, index, static_cast<int32_t>(value), Kind::I32, 0, nullptr,
                                   options, trace);
    }
    return write(&lists, receiver, index, value, Path::Runtime, options, trace);
}

// Binding explores both outcomes of each data-dependent branch. The layout
// query is static for the verified, closed element type. Neither a
// managed byref nor a vector reference survives a call or a safepoint.
interp::Result LinkedListItem::write(IntLists* lists, uint32_t receiver, int32_t index, uint64_t value,
                                     Path path, const interp::Options& options, Trace* trace,
                                     uint32_t depth, uint64_t steps) const {
    enum class Tag { This, Items, Index, Input, Size, Version, Zero, One, Reduced, Next, Source, Length, Refs };
    struct Word { Tag tag; uint64_t bits; };
    std::array<Word, stack_limit> stack{};
    size_t top = 0;
    const auto push = [&](Tag tag, uint64_t bits = 0) {
        require(top < target().max_stack, "list writer stack overflow");
        stack[top++] = {tag, bits};
    };
    const auto pop = [&](Tag tag) {
        require(top && stack[top - 1].tag == tag, "list writer stack mismatch");
        return stack[--top].bits;
    };
    const bool checking = path != Path::Runtime;
    interp::Result result;
    result.steps = steps;
    const auto fail = [&](int32_t status, uint32_t offset, const char* reason) {
        result.method = &target();
        result.image = &image();
        result.il_offset = offset;
        result.reason = reason;
        result.status = status;
        return result;
    };
    const auto words = closed_list_words(element_);
    if (!checking) {
        if (!writes() || search() || !words) return fail(3, 0, "read plan used as list writer");
        try {
            lists->items(receiver, element_);
        } catch (const StorageError&) {
            return fail(3, 0, "invalid list writer projection");
        }
        if (depth > options.max_depth) return fail(7, 0, "list call depth");
        if (options.on_enter) options.on_enter(options.user, target(), depth);
    }
    bool checked = false, reduced = false, stored = false, version = false, queried = false;
    bool compared = false, copied = false, valid = access_ == Access::Clear;
    size_t pc = 0;
    while (pc < body_.code.size()) {
        const auto& ins = body_.code[pc++];
        if (result.steps >= options.budget) return fail(7, ins.il, "list instruction budget");
        ++result.steps;
        const auto branch = [&](bool taken) {
            require(!top && ins.target > pc && ins.target < body_.code.size(), "invalid list writer branch");
            if (taken) pc = ins.target;
        };
        const auto service = [&](const Method& method) {
            if (trace) trace->at(trace->used++) = {&target(), &ins, &method, "service"};
        };
        switch (ins.op) {
        case 0x02: push(Tag::This); break;
        case 0x03:
            require(access_ != Access::Clear, "unexpected list index");
            push(Tag::Index, static_cast<uint32_t>(index));
            break;
        case 0x04:
            require(access_ == Access::Set, "unexpected list value");
            push(Tag::Input, value);
            break;
        case 0x16: push(Tag::Zero, ins.operand); break;
        case 0x17: push(Tag::One, ins.operand); break;
        case 0x7b:
            pop(Tag::This);
            if (ins.operand == size_field_) push(Tag::Size, checking ? 0 : lists->add_storage(receiver, element_).count);
            else if (ins.operand == version_field_)
                push(Tag::Version, checking ? 0 : lists->version(receiver));
            else {
                require(ins.operand == items_field_ && valid, "invalid list array load");
                push(Tag::Items);
            }
            break;
        case 0x37: case 0x44: {
            const auto rhs = static_cast<uint32_t>(pop(Tag::Size));
            const auto lhs = static_cast<uint32_t>(pop(Tag::Index));
            require(!checked && !valid, "invalid list writer guard");
            checked = true;
            valid = checking ? path != Path::Invalid : lhs < rhs;
            branch(valid);
            break;
        }
        case 0x2f: case 0x3c: {
            const auto rhs = static_cast<uint32_t>(pop(Tag::Size));
            const auto lhs = static_cast<uint32_t>(pop(Tag::Index));
            require(access_ == Access::Remove && reduced && !compared, "invalid array move guard");
            compared = true;
            branch(checking ? path == Path::Tail : static_cast<int32_t>(lhs) >= static_cast<int32_t>(rhs));
            break;
        }
        case 0x2c: case 0x39:
            branch(!pop(Tag::Refs));
            break;
        case 0x58: {
            const auto rhs = static_cast<uint32_t>(pop(Tag::One));
            require(top, "missing list add operand");
            if (stack[top - 1].tag == Tag::Index) push(Tag::Source, static_cast<uint32_t>(pop(Tag::Index)) + rhs);
            else push(Tag::Next, static_cast<uint32_t>(pop(Tag::Version)) + rhs);
            break;
        }
        case 0x59: {
            require(top, "missing list subtract operand");
            const bool length = stack[top - 1].tag == Tag::Index;
            const auto rhs = static_cast<uint32_t>(pop(length ? Tag::Index : Tag::One));
            push(length ? Tag::Length : Tag::Reduced, static_cast<uint32_t>(pop(Tag::Size)) - rhs);
            break;
        }
        case 0xa4: {
            require(access_ == Access::Set && !stored && valid && !version, "invalid list element store");
            const auto input = pop(Tag::Input);
            const auto at = static_cast<uint32_t>(pop(Tag::Index));
            pop(Tag::Items);
            if (!checking) {
                auto& data = lists->add_storage(receiver, element_).data;
                if (at >= data.size() / words) return fail(3, ins.il, "invalid list array bounds");
                if (words == 2) std::memcpy(data.data() + at * words, &input, sizeof(input));
                else data[at] = static_cast<int32_t>(input);
            }
            stored = true;
            break;
        }
        case 0x7d:
            require(valid, "unguarded list mutation");
            if (ins.operand == version_field_) {
                require(!version && (access_ == Access::Clear || stored || (compared && queried)),
                        "unexpected list version store");
                const auto bits = static_cast<uint32_t>(pop(Tag::Next));
                pop(Tag::This);
                if (!checking) lists->add_storage(receiver, element_).version = bits;
                version = true;
            } else {
                require(ins.operand == size_field_ && !reduced && (access_ == Access::Remove ||
                        (access_ == Access::Clear && version && queried)), "unexpected list size store");
                const auto count = static_cast<uint32_t>(pop(access_ == Access::Clear ? Tag::Zero : Tag::Reduced));
                pop(Tag::This);
                if (!checking) {
                    auto storage = lists->add_storage(receiver, element_);
                    if (count > storage.count) return fail(3, ins.il, "invalid list size");
                    storage.count = count;
                }
                reduced = true;
            }
            break;
        case 0x28:
            if (helper_ && ins.operand == helper_->token) {
                require(!top && checked && !valid && !version && !stored && !reduced, "invalid list fault path");
                if (!checking) Run{*this, nullptr, nullptr, result, options, trace}.call(
                    target(), ins, Throw, depth, {}, {});
                return result;
            }
            if (query_ && ins.operand == query_spec_) {
                require(!queried && !top && valid && (compared || version), "unexpected list layout query");
                queried = true;
                service(*query_);
                // The bound MethodSpec uses !0 and the registry admits only I4.
                push(Tag::Refs, static_cast<uint32_t>(has_references_));
            } else {
                require(copy_ && ins.operand == copy_->token && compared && !copied && !queried,
                        "unexpected list move");
                const auto length = static_cast<uint32_t>(pop(Tag::Length));
                const auto dst = static_cast<uint32_t>(pop(Tag::Index));
                pop(Tag::Items);
                const auto src = static_cast<uint32_t>(pop(Tag::Source));
                pop(Tag::Items);
                if (!checking) {
                    const auto capacity = lists->items(receiver).size();
                    if (!length || src > capacity || dst >= src || src - dst != 1 ||
                        length > capacity - src || capacity > 1u << 20)
                        return fail(3, ins.il, "invalid list move extent");
                    ArrayMove::Execution{*array_move_, nullptr, lists, {receiver}, {receiver}, result, options, trace}
                        .start(target(), ins, src, dst, length, depth);
                    if (result.status) return result;
                }
                copied = true;
            }
            break;
        case 0x2a:
            require(!top && version && valid && (access_ == Access::Set ? stored : reduced && queried) &&
                    (!checking || copied == (path == Path::Shift)), "invalid list mutation return");
            return result;
        default: throw metadata::ParseError{5, 0, "unsupported list writer instruction"};
        }
    }
    throw metadata::ParseError{5, 0, "missing list writer return"};
}
