// Included by linked_span_transfer.inc.
namespace novaclr::vm::typed {
namespace span_transfer_detail {

using Region = LinkedSpanTransfer::Region;

// Project VM cells to little-endian bytes for the duration of the checked
// SpanHelpers call. An intersecting range must use one region, including
// equal references. No pointer into a GC or frame pool is captured here.
inline void project(const LinkedByteMove& move, const Region& source, const Region& destination,
                    uint32_t width, uint64_t size, uint64_t& budget, uint32_t depth,
                    const LinkedByteMove::Trace& events) {
    if (!width || size != uint64_t{source.length} * width || source.length > destination.length ||
        (size && (!source.storage || !destination.storage || !source.read || !destination.write)))
        throw StorageError{3, "invalid projected move extent"};
    const uint64_t diff = source.offset > destination.offset ? source.offset - destination.offset
                                                           : destination.offset - source.offset;
    const bool shared = source.storage == destination.storage && diff < size;
    const auto extra = shared ? diff : 0;
    if (size > SIZE_MAX - extra) throw StorageError{7, "projected move too large"};
    const size_t count = static_cast<size_t>(size);
    const auto first = shared && source.offset > destination.offset ? static_cast<size_t>(extra) : 0;
    const auto last = shared && source.offset < destination.offset ? static_cast<size_t>(extra) : 0;
    std::vector<unsigned char> bytes(count ? count + static_cast<size_t>(extra) : 1);
    std::vector<unsigned char> output;
    for (uint32_t i = 0; i < source.length; ++i) {
        const auto value = source.read(i);
        for (uint32_t k = 0; k < width; ++k)
            bytes[first + size_t{i} * width + k] = static_cast<unsigned char>(value >> (8 * k));
    }
    if (shared) {
        move.run({bytes.data(), bytes.size(), first, last}, count, budget, depth, events);
    } else {
        output.resize(count ? count : 1);
        move.run(bytes.data(), output.data(), count, budget, depth, events);
    }
    const auto& data = shared ? bytes : output;
    for (uint32_t i = 0; i < source.length; ++i) {
        uint64_t value = 0;
        for (uint32_t k = 0; k < width; ++k)
            value |= uint64_t{data[last + size_t{i} * width + k]} << (8 * k);
        destination.write(i, value);
    }
}

}  // namespace span_transfer_detail

LinkedSpanTransfer::Result LinkedSpanTransfer::run(const Region& source, const Region& destination,
                                                   uint32_t start, uint32_t count, uint64_t& budget,
                                                   uint32_t depth, Observer trace, const MemoryWindow* window) const {
    using Op = SpanTransferRequest::Operation;
    const bool segment = request_.operation == Op::SegmentCtor;
    const bool extract = request_.extract();
    uint32_t backing = 0;
    enum class Tag : uint8_t { Empty, Number, Array, View, Destination, From, To, Local, Self, Type, Message,
                               Range, Short, Mismatch, Handle, Native, Text, Index, Interval, Pair, NullError,
                               Memory, Manager, Components, Snapshot, Output, Table, Auxiliary,
                               ClassSlot, ClassPointer };
    struct Value {
        Tag tag = Tag::Empty;
        uint64_t bits = 0;
        uint32_t length = 0;
        bool wide = false;
    };
    using Arguments = std::array<Value, 4>;
    const auto require = [](bool ok) {
        if (!ok) throw StorageError{3, "invalid span transfer operand"};
    };
    require((request_.memory() || request_.snapshot() || request_.string_copy() || extract) == (window != nullptr));
    if (extract) require(!window->manager && !window->string_owner && window->empty_segment &&
                         window->start <= source.length && window->length <= source.length - window->start &&
                         (source.storage || !source.length));
    std::array<Value, 2> projected{};
    Value published;
    uint32_t extent = source.length;
    const bool snapshot = request_.snapshot();
    Region snapshot_array;
    uint64_t published_type = 0;
    bool copied = false;
    const auto object = [&]() -> Value {
        require(window && source.storage <= UINT32_MAX && !(window->manager && window->string_owner));
        const auto kind = window->manager ? Tag::Manager : window->string_owner ? Tag::Text : Tag::Array;
        return {kind, source.storage, source.length};
    };
    std::u16string message;
    const auto literal = [&](uint64_t token) {
        const metadata::PeView pe(image().bytes);
        return metadata::UserStringHeap(pe).read(static_cast<uint32_t>(token), 0, 1024);
    };
    const auto number = [](uint64_t n) -> Value { return {Tag::Number, n}; };
    const auto execute = [&](auto& self, const Node& node, const Arguments& args, uint32_t frames) -> Value {
        if (!frames) throw StorageError{7, "span transfer call depth"};
        const auto& fn = node.body;
        const auto& method = *fn.method;
        std::array<Value, 8> stack{};
        std::array<Value, 6> locals{};
        const bool marshal = extract && method.name == "TryGetArray";
        const bool memory = window && Builder::memory_owner(method);
        const bool project = memory && method.name == "get_Span";
        Value constructed{memory ? Tag::Memory : Tag::View};
        size_t top = 0;
        const auto push = [&](Value item) {
            require(top < method.max_stack && top < stack.size() && item.tag != Tag::Empty);
            stack[top++] = item;
        };
        const auto pop = [&]() {
            require(top != 0);
            return stack[--top];
        };
        const auto take = [&](Tag tag) {
            const auto item = pop();
            require(item.tag == tag);
            return item;
        };
        const auto integer = [&] { return take(Tag::Number).bits; };
        for (size_t pc = 0; pc < fn.code.size();) {
            if (!budget) throw StorageError{7, "span transfer instruction budget"};
            --budget;
            const auto& edge = node.edges.at(pc);
            const auto& ins = fn.code[pc++];
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04: case 0x05:
                push(args.at(ins.op - 2));
                break;
            case 0x0f: push(args.at(ins.operand)); break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                if (marshal && (ins.operand == 1 || ins.operand == 2)) push(projected.at(ins.operand - 1));
                else push(locals.at(ins.operand));
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: {
                if (marshal) {
                    require(!ins.operand);
                    locals[0] = take(Tag::Array);
                    break;
                }
                if (project) {
                    const auto tag = ins.operand == 0 ? Tag::From : ins.operand == 2 ? object().tag :
                                     ins.operand == 5 ? Tag::View : Tag::Number;
                    locals.at(ins.operand) = take(tag);
                    break;
                }
                const auto tag = memory && method.name == "ToArray" ? Tag::View :
                                 method.name == "IsValueTypeImpl" ? Tag::Native :
                                 method.name == "GetSubArray" && ins.operand == 2 ? Tag::Snapshot :
                                 ins.operand >= 2 ? Tag::Index : Tag::Number;
                locals.at(ins.operand) = take(tag);
                break;
            }
            case 0x12: {
                const auto& local = locals.at(ins.operand);
                if (local.tag == Tag::Native || local.tag == Tag::Index || (memory && local.tag == Tag::View))
                    push(local);
                else push({Tag::Local, ins.operand});
                break;
            }
            case 0x16: case 0x17: case 0x18: case 0x1b: case 0x1e: case 0x1f: case 0x20:
                push(number(ins.operand));
                break;
            case 0x25: {
                const auto item = pop();
                push(item);
                push(item);
                break;
            }
            case 0x26: take(Tag::Type); break;
            case 0x50:
                require(published_type && take(Tag::ClassPointer).bits == published_type);
                push({Tag::Type, published_type});
                break;
            case 0x45: {
                const auto key = integer();
                if (key < ins.targets.size()) pc = ins.targets[static_cast<size_t>(key)];
                break;
            }
            case 0x38: pc = ins.target; break;
            case 0x66: push(number(static_cast<uint32_t>(~integer()))); break;
            case 0x2f: case 0xfe04: {
                const auto right = static_cast<uint32_t>(integer());
                const auto left = static_cast<uint32_t>(integer());
                const bool less = (left ^ 0x80000000u) < (right ^ 0x80000000u);
                if (ins.op == 0xfe04) push(number(less));
                else if (!less) pc = ins.target;
                break;
            }
            case 0x5f: case 0xfe01: case 0xfe03: {
                const auto right = integer();
                const auto left = pop();
                require(left.tag == Tag::Number || (ins.op == 0x5f && left.tag == Tag::Native));
                push(number(ins.op == 0x5f ? left.bits & right :
                            ins.op == 0xfe01 ? left.bits == right : left.bits > right));
                break;
            }
            case 0x2b: pc = ins.target; break;
            case 0x33: {
                const auto right = take(Tag::Type);
                if (take(Tag::Type).bits != right.bits) pc = ins.target;
                break;
            }
            case 0x75:
                require(edge.action == Action::RuntimeType);
                push(take(Tag::Type)); // Both exact RuntimeTypes came from validated handles.
                break;
            case 0x74:
                require(edge.action == Action::StringCast);
                push(take(Tag::Text));
                break;
            case 0x2c: case 0x2d: case 0x39: {
                const auto test = pop();
                require(test.tag == Tag::Number || test.tag == Tag::Array || test.tag == Tag::Text ||
                        test.tag == Tag::Type || test.tag == Tag::Manager);
                if ((test.bits != 0) == (ins.op == 0x2d)) pc = ins.target;
                break;
            }
            case 0x35: case 0x36: {
                const auto right = integer();
                const auto left = integer();
                if ((left > right) == (ins.op == 0x35)) pc = ins.target;
                break;
            }
            case 0x58: case 0x59: case 0x5a: {
                const auto right = take(Tag::Number);
                const auto left = take(Tag::Number);
                const auto bits = ins.op == 0x58 ? left.bits + right.bits :
                                  ins.op == 0x59 ? left.bits - right.bits : left.bits * right.bits;
                // Index arithmetic wraps at I4. The unsigned length guard
                // widens both arguments first, so its addition must not wrap.
                const bool wide = left.wide || right.wide;
                push({Tag::Number, wide ? bits : static_cast<uint32_t>(bits), 0, wide});
                break;
            }
            case 0x69: case 0x6e: case 0xd3: case 0xe0:
                push({Tag::Number, static_cast<uint32_t>(integer()), 0, ins.op != 0x69});
                break;
            case 0xd0:
                require(edge.action != Action::Unreachable);
                require(type_id_ != 0);
                push({Tag::Handle, edge.action == Action::TypeLiteral ? edge.child : type_id_});
                break;
            case 0xfe1c: push(number(request_.width())); break;
            case 0x54: {
                const auto n = take(Tag::Number);
                const auto dest = take(Tag::Local);
                require(extract && (dest.bits == 1 || dest.bits == 2));
                projected.at(static_cast<size_t>(dest.bits - 1)) = n;
                break;
            }
            case 0x81:
                published = take(Tag::View);
                take(Tag::Output);
                break;
            case 0x7e: {
                require(extract && edge.action == Action::EmptySegmentRead && !source.storage);
                auto& handle = *window->empty_segment;
                if (!handle) {
                    if (frames < 2) throw StorageError{7, "segment initializer depth"};
                    if (trace) trace(image(), method, ins, *edge.callee, "enter");
                    try {
                        const auto result = self(self, nodes_.at(edge.child), {}, frames - 1);
                        require(result.tag == Tag::Empty && backing);
                        handle = backing;
                    } catch (...) {
                        if (trace) trace(image(), method, ins, *edge.callee, "unwind");
                        throw;
                    }
                    if (trace) trace(image(), method, ins, *edge.callee, "return");
                }
                backing = handle;
                push({Tag::View});
                break;
            }
            case 0x80: {
                const auto value = take(Tag::View);
                require(extract && edge.action == Action::EmptySegmentWrite && !value.bits && !value.length &&
                        backing && backing == snapshot_array.storage && !*window->empty_segment);
                break;
            }
            case 0xfe15: {
                const auto target = pop();
                if (marshal) {
                    require(target.tag == Tag::Output);
                    published = {Tag::Empty};
                    break;
                }
                if (target.tag == Tag::Local)
                    locals.at(static_cast<size_t>(target.bits)) = {memory ? Tag::Memory : Tag::View};
                else {
                    require(target.tag == Tag::Self);
                    if (memory) require(!source.storage);
                    constructed = {memory ? Tag::Memory : Tag::View};
                }
                break;
            }
            case 0x8d: {
                const auto length = integer();
                if (extract) {
                    require(method.name == ".cctor" && !length && !source.storage &&
                            window->allocate && !snapshot_array.storage);
                    snapshot_array = window->allocate(0);
                    require(snapshot_array.storage && snapshot_array.storage <= UINT32_MAX && !snapshot_array.length);
                    push({Tag::Array, snapshot_array.storage});
                    break;
                }
                require(snapshot && window && window->allocate && !snapshot_array.storage &&
                        length && length <= INT32_MAX);
                snapshot_array = window->allocate(static_cast<uint32_t>(length));
                require(snapshot_array.length == length && snapshot_array.storage &&
                        snapshot_array.storage <= UINT32_MAX && snapshot_array.write);
                push({Tag::Snapshot, snapshot_array.storage, snapshot_array.length});
                break;
            }
            case 0x8e: {
                const auto array = take(Tag::Array);
                require(array.bits != 0);
                push(number(array.length));
                break;
            }
            case 0x7b: case 0x7c: {
                const auto view = pop();
                if (edge.action == Action::AuxiliaryData || edge.action == Action::ExposedClass) {
                    const bool table = edge.action == Action::AuxiliaryData;
                    require(view.tag == (table ? Tag::Table : Tag::Auxiliary) &&
                            published_type && view.bits == published_type);
                    push({table ? Tag::Auxiliary : Tag::ClassSlot, view.bits});
                    break;
                }
                if (edge.action == Action::MemoryObject || edge.action == Action::MemoryIndex ||
                    edge.action == Action::MemoryCount) {
                    require(view.tag == Tag::Memory);
                    if (edge.action == Action::MemoryObject) push(object());
                    else push(number(edge.action == Action::MemoryIndex ? view.bits : view.length));
                    break;
                }
                if (edge.action == Action::ComponentFlags) {
                    require(view.tag == Tag::Components);
                    // Only the array/string component bit is consumed by this getter.
                    push(number(view.bits ? 0x80000000u : 0u));
                    break;
                }
                if (edge.action == Action::StringLength || edge.action == Action::StringReference) {
                    require(view.tag == Tag::Text);
                    if (!view.bits)
                        throw Failure{{6, method.token, ins.il, "System.NullReferenceException", &image()}, {}, {}};
                    push(edge.action == Action::StringLength ? number(view.length) : Value{Tag::From});
                    break;
                }
                if (edge.action == Action::IndexValue) {
                    require(view.tag == Tag::Index);
                    push(number(view.bits));
                    break;
                }
                if (edge.action == Action::RangeStart || edge.action == Action::RangeEnd) {
                    require(view.tag == Tag::Interval);
                    push({Tag::Index, edge.action == Action::RangeStart ? view.bits : view.length});
                    break;
                }
                if (edge.action == Action::Item1 || edge.action == Action::Item2) {
                    require(view.tag == Tag::Pair);
                    push(number(edge.action == Action::Item1 ? view.bits : view.length));
                    break;
                }
                if (edge.action == Action::TypeField || edge.action == Action::NativeField ||
                    edge.action == Action::AddressField || edge.action == Action::TableFlags) {
                    const auto expected = edge.action == Action::TypeField ? Tag::Handle :
                                          edge.action == Action::NativeField ? Tag::Type : Tag::Native;
                    require(view.tag == expected && type_id_ && view.bits &&
                            (view.bits == type_id_ || (edge.action == Action::TypeField && window)));
                    if (request_.subarray() && edge.action == Action::TypeField) {
                        require(view.bits == type_id_ && !published_type);
                        published_type = view.bits;
                    }
                    // The validated primitive derives from System.ValueType.
                    // Only the category bits read by MethodTable IL are projected.
                    if (edge.action == Action::TableFlags) push(number(0x00040000u));
                    else push({edge.action == Action::TypeField ? Tag::Type : Tag::Native, view.bits});
                    break;
                }
                require(view.tag == Tag::View || view.tag == Tag::Destination);
                if (edge.action == Action::SegmentArray) push({Tag::Array, source.storage, source.length});
                else if (edge.action == Action::SegmentOffset) push(number(view.bits));
                else if (edge.action == Action::Length) push(number(view.length));
                else push({view.tag == Tag::View ? Tag::From : Tag::To, view.bits});
                break;
            }
            case 0x7d:
                if (edge.action == Action::MemoryObject) {
                    const auto owner = take(object().tag);
                    require(owner.bits == source.storage);
                    backing = static_cast<uint32_t>(owner.bits);
                } else if (edge.action == Action::MemoryIndex) constructed.bits = integer();
                else if (edge.action == Action::MemoryCount) constructed.length = static_cast<uint32_t>(integer());
                else if (edge.action == Action::AddressField) constructed = take(Tag::Native);
                else if (edge.action == Action::SegmentArray) {
                    const auto array = take(Tag::Array);
                    require((segment || extract) && array.bits && array.bits <= UINT32_MAX &&
                            array.bits == (source.storage ? source.storage : snapshot_array.storage));
                    backing = static_cast<uint32_t>(array.bits);
                } else if (edge.action == Action::SegmentOffset) constructed.bits = integer();
                else if (edge.action == Action::IndexValue) constructed = {Tag::Index, integer()};
                else if (edge.action == Action::Item1) constructed = {Tag::Pair, integer()};
                else if (edge.action == Action::Item2) {
                    require(constructed.tag == Tag::Pair);
                    constructed.length = static_cast<uint32_t>(integer());
                } else if (edge.action == Action::Reference) constructed.bits = take(Tag::From).bits;
                else constructed.length = static_cast<uint32_t>(integer());
                take(Tag::Self);
                break;
            case 0x72: push({Tag::Message, ins.operand}); break;
            case 0x7a: {
                const auto error = pop();
                require(error.tag == Tag::Range || error.tag == Tag::Short ||
                        error.tag == Tag::Mismatch || error.tag == Tag::NullError);
                const char* reason = error.tag == Tag::Range ? "System.ArgumentOutOfRangeException" :
                                     error.tag == Tag::NullError ? "System.ArgumentNullException" :
                                     error.tag == Tag::Short ? "System.ArgumentException" :
                                                               "System.ArrayTypeMismatchException";
                const auto parameter = error.bits ? literal(error.bits) : std::u16string{};
                if (trace) trace(image(), method, ins, method, "throw");
                throw Failure{{6, method.token, ins.il, reason, &image()}, message, parameter};
            }
            case 0x28: case 0x6f: case 0x73: {
                const auto& callee = *edge.callee;
                const auto event = [&](const char* action) {
                    if (trace) trace(image(), method, ins, callee, action);
                };
                if (edge.action == Action::Call || edge.action == Action::Construct ||
                    edge.action == Action::Move || edge.action == Action::ArrayEmpty) {
                    if (frames < 2) throw StorageError{7, "span transfer call depth"};
                    event("enter");
                    try {
                        if (edge.action == Action::ArrayEmpty) {
                            require(snapshot && window && window->empty && empty_ && !snapshot_array.storage);
                            snapshot_array.storage = window->empty(*empty_);
                            require(snapshot_array.storage && snapshot_array.storage <= UINT32_MAX);
                            push({Tag::Snapshot, snapshot_array.storage});
                        } else if (edge.action == Action::Move) {
                            const auto size = integer();
                            const auto from = take(Tag::From);
                            require(!take(Tag::To).bits && move_);
                            LinkedByteMove::Trace events;
                            if (trace) {
                                events = [&](const Method& parent, const Instruction& site, const Method& child,
                                             const char* action) {
                                    if (action) trace(image(), parent, site, child, action);
                                };
                            }
                            if (snapshot) {
                                require(window && window->borrow && !copied && snapshot_array.length &&
                                        from.bits <= extent && snapshot_array.length <= extent - from.bits);
                                const auto view = window->borrow(static_cast<uint32_t>(from.bits),
                                                                 snapshot_array.length);
                                require(view.length == snapshot_array.length && view.storage != snapshot_array.storage);
                                span_transfer_detail::project(*move_, view, snapshot_array, request_.width(),
                                                              size, budget, frames - 1, events);
                                copied = true;
                            } else {
                                require(!from.bits);
                                span_transfer_detail::project(*move_, source, destination, request_.width(),
                                                              size, budget, frames - 1, events);
                            }
                        } else {
                            Arguments input{};
                            const bool instance = !(callee.flags & 0x10);
                            const bool create = edge.action == Action::Construct;
                            const size_t arity = callee.parameter_count + (instance ? 1u : 0u);
                            require(arity <= input.size() && (!create || instance));
                            for (size_t n = arity; n > (create ? 1u : 0u); --n) input[n - 1] = pop();
                            if (create) input[0] = {Tag::Self};
                            const auto result = self(self, nodes_.at(edge.child), input, frames - 1);
                            if (result.tag != Tag::Empty) push(result);
                        }
                    } catch (...) {
                        event("unwind");
                        throw;
                    }
                    event("return");
                    break;
                }
                event("service");
                switch (edge.action) {
                case Action::ArrayTable: {
                    const auto owner = take(Tag::Array);
                    require(owner.bits && owner.bits == source.storage && published_type == type_id_ && type_id_);
                    push({Tag::Table, type_id_});
                    break;
                }
                case Action::ClassPointer:
                    require(published_type && take(Tag::ClassSlot).bits == published_type);
                    push({Tag::ClassPointer, published_type});
                    break;
                case Action::ObjectType: {
                    const auto owner = take(object().tag);
                    require(owner.bits && owner.bits == source.storage && type_id_);
                    // TypeDefs are word-aligned logical identities. Distinguish
                    // the vector of T from T and from the actual String TypeDef.
                    push({Tag::Type, owner.tag == Tag::Text ? edge.child : type_id_ | 1u});
                    break;
                }
                case Action::NullRef: push({Tag::From}); break;
                case Action::StringAs: push(take(Tag::Text)); break;
                case Action::ArrayCast: push(take(Tag::Array)); break;
                case Action::ManagerCast: push(take(Tag::Manager)); break;
                case Action::ComponentTable: {
                    const auto owner = take(object().tag);
                    require(owner.bits && owner.bits == source.storage);
                    push({Tag::Components, owner.tag != Tag::Manager});
                    break;
                }
                case Action::ManagerView: {
                    require(take(Tag::Manager).bits == source.storage && window && window->manager);
                    extent = window->manager();
                    push({Tag::View, 0, extent});
                    break;
                }
                case Action::ArrayReference: {
                    const auto value = pop();
                    if (value.tag == Tag::Snapshot) {
                        require(snapshot && snapshot_array.storage && value.bits == snapshot_array.storage);
                        push({Tag::To});
                    } else {
                        require(value.tag == Tag::Array && value.bits);
                        push({Tag::From});
                    }
                    break;
                }
                case Action::Add: {
                    const auto offset = integer();
                    const auto location = take(Tag::From);
                    require(location.bits <= extent && offset <= extent - location.bits);
                    push({Tag::From, location.bits + offset});
                    break;
                }
                case Action::As: {
                    const auto location = pop();
                    require(location.tag == Tag::From || location.tag == Tag::To);
                    push(location);
                    break;
                }
                case Action::ContainsReferences: push(number(0)); break;
                case Action::Message:
                    message = linked_resource(image(), literal(take(Tag::Message).bits));
                    push({Tag::Message});
                    break;
                case Action::RangeException: push({Tag::Range}); break;
                case Action::NamedRangeException: case Action::NullException: {
                    const auto name = take(Tag::Message);
                    require(name.bits != 0);
                    push({edge.action == Action::NullException ? Tag::NullError : Tag::Range, name.bits});
                    break;
                }
                case Action::ShortException: {
                    const auto parameter = take(Tag::Message);
                    require(parameter.bits && !take(Tag::Message).bits);
                    push({Tag::Short, parameter.bits});
                    break;
                }
                case Action::MismatchException: push({Tag::Mismatch}); break;
                default: throw StorageError{5, "unsupported span transfer service"};
                }
                break;
            }
            case 0x2a:
                require(top <= 1);
                if (method.name == ".ctor") {
                    require(!top);
                    return constructed;
                }
                if (top) return pop();
                return {Tag::Empty};
            default: throw StorageError{3, "unexpected span transfer instruction"};
            }
        }
        throw StorageError{3, "span transfer return missing"};
    };
    Arguments args{};
    const auto op = request_.operation;
    if (request_.interval()) {
        // Preserve the caller's raw I4 length, including negative values.
        // Only the original method decides whether either endpoint is valid.
        require(!source.storage && !destination.storage && (request_.range_receiver() || !count));
        args[0] = {request_.range_receiver() ? Tag::Interval : Tag::Index, start, count};
        if (request_.arity) args[1] = number(source.length);
    } else if (extract) {
        args[0] = {Tag::Memory, window->start, window->length};
        args[1] = {Tag::Output};
    } else if (request_.segment_getter()) {
        require(source.storage && source.storage <= UINT32_MAX &&
                start <= source.length && count <= source.length - start);
        args[0] = {Tag::View, start, count};
    } else if (request_.span_snapshot()) {
        args[0] = {Tag::View, 0, source.length};
    } else if (request_.string_copy() || request_.subarray()) {
        args[0] = object();
        if (request_.subarray()) args[1] = {Tag::Interval, start, count};
        else if (request_.string_to_span()) args[1] = {Tag::Destination, 0, destination.length};
    } else if (window) {
        if (request_.from_array()) {
            const size_t pos = op == Op::MemoryCtor ? 1u : 0u;
            if (pos) args[0] = {Tag::Self};
            args[pos] = object();
            if (request_.arity == 3) {
                args[pos + 1] = number(start);
                args[pos + 2] = number(count);
            }
        } else if (op != Op::MemoryEmpty) {
            args[0] = {Tag::Memory, window->start, window->length};
            if (op == Op::MemorySlice) {
                args[1] = number(start);
                if (request_.arity == 2) args[2] = number(count);
            }
        }
    } else if (request_.text()) {
        args[0] = {Tag::Text, source.storage != 0, source.length};
        if (op == Op::StringRange) args[1] = {Tag::Interval, start, count};
        else if (op == Op::StringIndex) args[1] = {Tag::Index, start};
        else {
            if (request_.arity > 1) args[1] = number(start);
            if (request_.arity > 2) args[2] = number(count);
        }
    } else if (request_.array() || op == Op::ArrayCtor || segment) {
        const size_t pos = request_.array() ? 0u : 1u;
        if (pos) args[0] = {Tag::Self};
        args[pos] = {Tag::Array, segment ? source.storage : source.storage != 0, source.length};
        if (request_.arity > 1) args[pos + 1] = number(start);
        if (request_.arity > 2) args[pos + 2] = number(count);
    } else {
        args[0] = {Tag::View, 0, source.length};
        if (request_.copy()) args[1] = {Tag::Destination, 0, destination.length};
        if (op == Op::Slice) {
            args[1] = number(start);
            if (request_.arity == 2) args[2] = number(count);
        }
    }
    const auto result = execute(execute, nodes_.front(), args, depth);
    if (request_.interval()) {
        const bool pair = op == Op::RangeOffsets;
        require(result.tag == (pair ? Tag::Pair : request_.range_receiver() ? Tag::Index : Tag::Number) &&
                result.bits <= UINT32_MAX);
        if (pair) return {static_cast<uint32_t>(result.bits), result.length, 0};
        return {0, 0, static_cast<uint32_t>(result.bits)};
    }
    if (extract) {
        // The verified owners are null/default or byte arrays. Require the
        // managed success path to have executed stobj with the actual slice.
        require(result.tag == Tag::Number && result.bits == 1 && published.tag == Tag::View &&
                published.bits == window->start && published.length == window->length && backing &&
                backing == (source.storage ? source.storage : *window->empty_segment));
        return {static_cast<uint32_t>(published.bits), published.length, static_cast<uint32_t>(result.bits)};
    }
    if (request_.segment_getter()) {
        const bool array = op == Op::SegmentArray;
        require(result.tag == (array ? Tag::Array : Tag::Number) && result.bits <= UINT32_MAX);
        return {0, 0, static_cast<uint32_t>(result.bits)};
    }
    if (snapshot) {
        require(result.tag == Tag::Snapshot && result.bits == snapshot_array.storage && snapshot_array.storage &&
                result.length == snapshot_array.length && copied == (snapshot_array.length != 0));
        return {0, result.length, static_cast<uint32_t>(result.bits)};
    }
    if (request_.memory() && op != Op::MemoryLength && op != Op::MemoryIsEmpty) {
        const bool span = op == Op::MemorySpan;
        require(result.tag == (span ? Tag::View : Tag::Memory));
        if (!window->manager || span)
            require(result.bits <= extent && result.length <= extent - result.bits);
        require(result.bits <= UINT32_MAX && (span || backing == source.storage));
        return {static_cast<uint32_t>(result.bits), result.length, backing};
    }
    if (request_.view() || segment) {
        require(result.tag == Tag::View && result.bits <= source.length &&
                result.length <= source.length - result.bits);
        require(!segment || (backing && backing == source.storage));
        return {static_cast<uint32_t>(result.bits), result.length, backing};
    }
    require(result.tag == (op == Op::Copy || op == Op::StringCopy ? Tag::Empty : Tag::Number));
    return {0, 0, static_cast<uint32_t>(result.bits)};
}

}  // namespace novaclr::vm::typed
