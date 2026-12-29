// Slots carry logical identities only. A private copy, an unpublished tail
// array, a RuntimeType and an address of a local cannot escape this graph.
struct LinkedBuilderAppend::Program::Execution {
    const Program& plan;
    Builders* storage = nullptr;
    StringPool* strings = nullptr;
    uint32_t receiver = 0;
    const interp::Options* options = nullptr;
    Trace* trace = nullptr;
    const LinkedStreamArray::Allocate* issue = nullptr;
    Outcome outcome{};
    using Fields = std::array<uint32_t, 5>;
    Fields original{}, current{}, copy{};
    uint32_t extent = 0, replacement = 0, index = 0, vector = 0;
    uint32_t array_type = 0, handle_value = 0, stack_value = 0;
    char16_t unit = 0;
    bool cloned = false;

    struct Slot { Tag tag = Nil; uint32_t bits = 0, high = 0; };
    using Arguments = std::array<uint32_t, 6>;
    struct Frame {
        bool reached = false;
        size_t count = 0;
        std::array<Slot, 8> stack{};
        std::array<Slot, 7> locals{};
    };

#include "vm/typed/linked_builder_text_storage.inc"
#include "vm/typed/linked_builder_cursor_run.inc"
#include "vm/typed/linked_builder_memory_run.inc"

    // Services only see verified local addresses and closed array handles.
    // The regular GC methods decide whether to use newarr or the QCall.
    uint32_t allocate(uint32_t length) {
        if (replacement) throw StorageError{3, "multiple live tail allocations"};
        if (plan.byte_allocation()) {
            if (!issue || !length || length != extent) throw StorageError{3, "invalid snapshot allocation"};
            replacement = (*issue)(length);
            return replacement;
        }
        if (is_inserting()) {
            storage->prepare_insert(receiver, length);
            replacement = length;
            const auto chunk_id = chunks + 1;
            if (chunk_nodes.size() <= chunk_id) chunk_nodes.resize(chunk_id + 1);
            auto& node = chunk_nodes[chunk_id];
            node.capacity = length;
            node.chars.assign(length, 0);
            node.loaded = true;
            node.chars_loaded = true;
            insert_dirty = true;
            return chunk_id;
        }
        if (rebuilding) {
            valid(length && length <= static_cast<size_t>(original[Offset]) + extent && staged.empty());
        } else {
            storage->prepare_tail(receiver, length, staged.size());
        }
        replacement = length;
        return 2;
    }

    uint32_t service(Role role, const Arguments& args, Frame& frame) {
        if (role == Accelerated || role == Vector128Accel) return 0; // Scalar profile only.
        if (role == BitwiseEquatable) return 1; // Closed primitive Char is bitwise equatable.
        if (role == AsUShort) return args[0];
        if (role == BitCastUShort) return args[0] & 0xffffu;
        if (role >= NullReference && role <= SpanReference) return view_service(role, args);
        switch (role) {
        case AllocateString:
            valid(args[0] && args[0] == array_type && !source_text);
            if (plan.root == InternalSlice) {
                valid(args[1] == slice_length);
            } else valid(is_returning_text() && args[1] <= storage->contents(receiver).size());
            staged.resize(args[1]);
            source_text = UINT32_MAX;
            return source_text;
        case ArgumentCtor:
            outcome.message = args[0];
            return Argument;
        case Resource:
            return strings->create(linked_resource(plan.core, strings->text(args[0])));
        case ActualCtor:
            outcome.parameter = args[0];
            outcome.has_actual = true;
            outcome.actual = args[1];
            outcome.message = args[2];
            return ActualCtor;
        case NullCtor:
            outcome.parameter = args[0];
            return NullCtor;
        case FormatMessage: {
            const uint32_t ids[]{args[1], strings->create(builder_scalar(8, args[2]))};
            return strings->format(strings->text(args[0]), ids, 2);
        }
        case Range:
            outcome.parameter = args[0];
            outcome.message = args[1];
            return Range;
        case Argument:
            outcome.message = args[0];
            outcome.parameter = args[1];
            return Argument;
        case Mismatch: case DefaultRange: return role;
        case ArrayData:
            valid(args[0] != 0);
            if (plan.projection() || (is_appending_memory() && args[0] == output_array)) {
                valid(args[0] == output_array && bounds && bounds->present && !bounds->text);
                return borrow(0);
            }
            if (is_reading() || is_replacing()) return borrow(args[0] == output_array ? 0 : args[0]);
            if (args[0] == active_input_array()) {
                valid(plan.root == AppendArray || plan.root == InsertArray);
                return borrow(0);
            }
            return borrow(args[0]);
        case AddChar: case AddNative: return advance(args[0], args[1]);
        case AsByte: return args[0];
        case Memory: return Memory;
        case ContainsRefs:
            // Both closed element types are unmanaged primitives.
            return 0;
        case AsPointer: return args[0];
        case NewArray:
            // Only normal unpinned SZARRAY allocation into the issuing
            // worker's live local is supported. No native pointer escapes.
            if (!array_type || args[0] != array_type || args[2] != 0x10 || args[3] != 1 ||
                frame.locals[1].tag != Vec || frame.locals[1].bits)
                throw StorageError{3, "invalid closed array allocation"};
            frame.locals[1].bits = allocate(args[1]);
            return 0;
        default: throw StorageError{3, "unknown allocation service"};
        }
    }

    // Check both successors, including joins reached from a loop. A local
    // lost at a later join must invalidate every downstream use.
    uint32_t run(Role role, Arguments args, uint32_t depth) {
        const auto& body = plan.bodies[role];
        const auto& spec = rule(role);
        const auto& method = *body.fn.method;
        const auto& code = body.fn.code;
        const bool verify = !options;
        uint32_t il = 0;
        const auto fail_at = [&](int32_t status, const char* why) {
            throw ir::Error{status, method.token, il, why, &plan.core.image};
        };
        const auto check = [&](bool valid) {
            if (!valid) fail_at(3, role == InternalSlice ? "invalid internal substring stack or storage" :
                                       "invalid StringBuilder stack or storage");
        };
        Frame frame;
        frame.reached = true;
        std::vector<uint32_t> pending;
        std::vector<Frame> incoming;
        if (verify) {
            incoming.resize(code.size());
            incoming.at(0) = frame;
            pending.push_back(0);
        } else {
            if (depth > options->max_depth) fail_at(7, "StringBuilder call depth");
            if (options->on_enter) options->on_enter(options->user, method, depth);
        }
        const auto merge = [&](uint32_t pc) {
            check(pc < incoming.size());
            auto& dest = incoming[pc];
            if (!dest.reached) {
                dest = frame;
                pending.push_back(pc);
                return;
            }
            check(frame.count == dest.count);
            for (size_t i = 0; i < frame.count; ++i) check(frame.stack[i].tag == dest.stack[i].tag);
            bool changed = false;
            for (size_t i = 0; i < frame.locals.size(); ++i) {
                if (dest.locals[i].tag == Nil || frame.locals[i].tag == dest.locals[i].tag) continue;
                dest.locals[i] = {};
                changed = true;
            }
            if (changed) pending.push_back(pc);
        };
        const auto push = [&](Tag tag, uint32_t bits = 0) {
            check(tag != Nil && frame.count < method.max_stack);
            frame.stack[frame.count++] = {tag, bits};
        };
        const auto pop = [&](Tag tag) {
            check(frame.count && (frame.stack[frame.count - 1].tag == tag ||
                  (role == CursorCtor && frame.stack[frame.count - 1].tag == NullRef &&
                   (tag == Ref || tag == SeriesRef))));
            return frame.stack[--frame.count].bits;
        };
        const auto push_wide = [&](uint64_t value) {
            push(Wide, static_cast<uint32_t>(value));
            frame.stack[frame.count - 1].high = static_cast<uint32_t>(value >> 32);
        };
        const auto pop_wide = [&]() {
            const auto low = pop(Wide);
            return (uint64_t(frame.stack[frame.count].high) << 32) | low;
        };
        const auto event = [&](const Instruction& ins, const Method& callee, const char* name) {
            if (trace) trace->at(trace->used++) = {&method, &ins, &callee, name};
        };
        uint32_t pc = 0;
        while (verify ? !pending.empty() : pc < code.size()) {
            if (verify) {
                pc = pending.back();
                pending.pop_back();
            }
            if (role == ScalarFill && pc >= 4 && pc < code[3].target)
                fail_at(5, "unreachable SIMD Fill region");
            if (role == ReplaceValue && ((pc >= 2 && pc < 6) || pc >= code[5].target))
                fail_at(5, "unreachable SIMD Replace region");
            const auto& ins = code[pc];
            const auto& edge = body.edges[pc];
            il = ins.il;
            if (verify) {
                frame = incoming[pc];
                check(frame.reached);
            } else {
                if (outcome.result.steps >= options->budget) fail_at(7, "StringBuilder instruction budget");
                ++outcome.result.steps;
            }
            ++pc;
            bool next = true;
            const auto branch = [&](bool take) {
                if (ins.target < pc && !(role == FindChunk && ins.op == 0x30) &&
                    !(role == ScalarFill && ins.op == 0x44 && ins.target >= code[3].target) &&
                    !(role == ReplaceValue && ins.op == 0x37 && ins.target >= 6 && ins.target < code[5].target) &&
                    !(role == ReplaceCharRange && ins.op == 0x2b) &&
                    !(role == InsertSpanRepeat && ins.op == 0x30) &&
                    !(role == MakeRoom && ins.op == 0x30) &&
                    !(role == ReplaceChunk && ins.op == 0x2b) &&
                    !(role == AppendCore && ins.op == 0x30) &&
                    !(role == ChunkCopy && ins.op == 0x30) &&
                    !(role == Snapshot && ins.op == 0x2d) && !(role == ChunkCount && ins.op == 0x2d) &&
                    !(role == SeriesCtor && ins.op == 0x31) && !(role == CursorMove && ins.op == 0x33))
                    fail_at(5, "unexpected StringBuilder backedge");
                if (verify) merge(ins.target);
                else if (take) pc = ins.target;
            };
            const auto op = ins.op;
            try {
                switch (op) {
                case 0x00: break;
                case 0x10:
                    check((role == ChunkCopy && ins.operand == 3) ||
                          (role == ChunkCount && !ins.operand) ||
                          (role == SeriesCtor && (ins.operand == 1 || ins.operand == 2)) ||
                          (role == InsertSpanRepeat && ins.operand == 3) ||
                          (role == ReplaceChunk && (ins.operand == 3 || ins.operand == 4)) ||
                          (role == AppendCore && (ins.operand == 2 || ins.operand == 3)));
                    args[ins.operand] = pop(spec.args.at(ins.operand));
                    break;
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                    check(ins.operand < spec.args.size());
                    push(spec.args[ins.operand], args[ins.operand]);
                    break;
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                    check(ins.operand < method.local_count && ins.operand < frame.locals.size());
                    push(frame.locals[ins.operand].tag, frame.locals[ins.operand].bits);
                    break;
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: {
                    check(ins.operand < method.local_count && ins.operand < frame.locals.size());
                    const auto tag = local_tag(role, ins.operand);
                    if (tag == Wide) {
                        const auto w = pop_wide();
                        frame.locals[ins.operand] = {Wide, static_cast<uint32_t>(w), static_cast<uint32_t>(w >> 32)};
                    } else {
                        frame.locals[ins.operand] = {tag, pop(tag)};
                    }
                    break;
                }
                case 0x0f:
                    if ((role == AppendView && ins.operand == 1) || (role == ReadReference && !ins.operand) ||
                        ((role == InsertView || role == InsertSpanRepeat) && ins.operand == 2)) {
                        push(ReadAddress, args[ins.operand]);
                    } else if ((role == ChunkCopy && ins.operand == 2) || (role == CopyTo && ins.operand == 1) ||
                               ((role == SpanReplace || role == WriteReference) && !ins.operand)) {
                        push(WriteAddress, args[ins.operand]);
                    } else if (role == InsertChar && ins.operand == 2) {
                        push(CharRef, verify ? 0 : borrow(0, 0));
                    } else if (role == GenericComparerEquals && ins.operand == 1) {
                        push(UnitAddress, args[1]);
                    } else if (role == AppendBool && ins.operand == 1) {
                        push(BoolAddress, args[1]);
                    } else if (role == AppendMemory && ins.operand == 1) {
                        push(MemoryAddress, args[1]);
                    } else {
                        check(ins.operand == 0 && spec.args.at(0) == Handle);
                        push(HandleAddress, args[0]);
                    }
                    break;
                case 0x12: {
                    check(ins.operand < method.local_count && ins.operand < frame.locals.size());
                    auto& slot = frame.locals[ins.operand];
                    if (role == ViewGetter) {
                        check(ins.operand == 5 && slot.tag == WriteSpan);
                        push(WriteAddress, slot.bits);
                    } else if (role == ChunkCopy) {
                        check(ins.operand == 6 && slot.tag == ReadSpan);
                        push(ReadAddress, slot.bits);
                    } else if (role == MakeRoom) {
                        check(ins.operand == 4 && slot.tag == ReadSpan);
                        push(ReadAddress, slot.bits);
                    } else if (role == ReplaceChunk) {
                        check(ins.operand == 1 && slot.tag == ReadSpan);
                        push(ReadAddress, slot.bits);
                    } else if (role == InsertRef) {
                        check(ins.operand == 0 || ins.operand == 1);
                        if (!ins.operand) { slot = {Ref, 0}; push(RefAddress, 1); }
                        else { slot = {Num, 0}; push(IntAddress, 1); }
                    } else if (role == InsertSpanRepeat) {
                        check(ins.operand == 2 || ins.operand == 3);
                        if (ins.operand == 2) { slot = {Ref, 0}; push(RefAddress, 1); }
                        else { slot = {Num, 0}; push(IntAddress, 1); }
                    } else if (role == StringAsSpan) {
                        check(!ins.operand && slot.tag == Nil);
                        slot = {ReadSpan, verify ? 0 : new_view()};
                        push(ReadAddress, slot.bits);
                    } else if (role == Repeat || role == ExpandRepeat) {
                        check(ins.operand == (role == Repeat ? 2u : 4u) && slot.tag == WriteSpan);
                        push(WriteAddress, slot.bits);
                    } else if (role == ArrayCopy) {
                        check(!ins.operand && slot.tag == WriteSpan);
                        push(WriteAddress, slot.bits);
                    } else if (role == Worker) {
                        check(ins.operand == 1 && slot.tag == Vec);
                        push(Cell, ins.operand);
                    } else if (role == ExpandRef) {
                        check(ins.operand == 3 && slot.tag == ReadSpan);
                        push(ReadAddress, slot.bits);
                    } else if (role == ValueImpl || role == MakeString) {
                        check(ins.operand == 0 && slot.tag == NativeHandle);
                        push(NativeAddress, slot.bits);
                    } else {
                        check(role == AsSpan && ins.operand == 0 && slot.tag == Nil);
                        slot = {WriteSpan, verify ? 0 : new_view()};
                        push(WriteAddress, slot.bits);
                    }
                    break;
                }
                case 0xfe15: {
                    if (role == CharMemoryCtor) {
                        const auto target = pop(MemoryAddress);
                        check(verify || target == 1);
                        if (!verify) part(MemoryItems) = part(MemoryIndex) = part(MemoryLength) = 0;
                        break;
                    }
                    const auto target = pop(role == ReadArray || role == StringAsSpan ? ReadAddress : WriteAddress);
                    if (!verify) view(target) = {};
                    break;
                }
                case 0x14:
                    check(role == Worker || role == CursorCtor || role == NextChunk);
                    push(role == Worker ? Vec : role == NextChunk ? Ref : NullRef);
                    break;
                case 0x15:
                    check(role == SeriesCtor);
                    push(Num, UINT32_MAX);
                    break;
                case 0x71:
                    if (role == ReplaceValue) {
                        const auto ref = pop(CharRef);
                        uint32_t value = 0;
                        if (!verify) {
                            valid(ref == references.size() && ref > args[0]);
                            const auto src = access(ref, 1);
                            const auto base = access(args[0], args[4]);
                            valid(src.array == base.array && src.offset >= base.offset &&
                                  src.offset - base.offset < args[4]);
                            value = replace_char(src.array, src.offset);
                            references.pop_back();
                        }
                        push(Num, value);
                        break;
                    }
                    check(role == CursorCopy);
                    push(CursorValue, pop(CursorAddress));
                    break;
                case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
                case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                    push(Num, ins.operand);
                    break;
                case 0x25: {
                    check(frame.count != 0);
                    const auto top = frame.stack[frame.count - 1];
                    push(top.tag, top.bits);
                    frame.stack[frame.count - 1].high = top.high;
                    break;
                }
                case 0x26:
                    check(frame.count != 0);
                    --frame.count;
                    break;
                case 0x45: {
                    check(role == ArgumentName);
                    const auto index_value = pop(Num);
                    for (const auto dest : ins.targets) {
                        check(dest >= pc);
                        if (verify) merge(dest);
                    }
                    if (!verify && index_value < ins.targets.size()) pc = ins.targets[index_value];
                    break;
                }
                case 0x38: check(role == ArgumentName); [[fallthrough]];
                case 0x2b: branch(true); next = false; break;
                case 0x3a:
                    check(role == ScalarFill);
                    branch(pop(Num) != 0);
                    break;
                case 0x39:
                    if (role == ScalarFill) {
                        // Only the verified recursive intrinsic can supply
                        // this condition. The SIMD successor is dead.
                        check(pc == 4 && !pop(Num));
                        branch(true);
                        next = false;
                        break;
                    }
                    check(role == ViewGetter || role == SpanReplace);
                    [[fallthrough]];
                case 0x2c: case 0x2d: {
                    if (op == 0x2c && role == ReplaceValue && pc == 2) {
                        check(!pop(Num));
                        branch(true);
                        next = false;
                        break;
                    }
                    check(frame.count != 0);
                    const auto tag = frame.stack[frame.count - 1].tag;
                    check(tag == Num || tag == TypeObject || tag == Text || tag == Vec ||
                          (role == GenericComparerEquals && tag == BoxedInt) ||
                          ((role == SetLength || role == MakeChunk || role == AppendBuilder ||
                            role == AppendBuilderSlice) && tag == Ref) ||
                          (role == ScalarFill && tag == NativeCount) ||
                          ((role == Snapshot || role == CursorCurrent || role == ChunkCount) && tag == Ref) ||
                          (role == CursorMove && tag == SeriesRef));
                    branch((pop(tag) != 0) == (op == 0x2d));
                    break;
                }
                case 0x2e: {
                    check(role == SetLength || role == NextChunk);
                    const auto right = pop(Ref);
                    branch(pop(Ref) == right);
                    break;
                }
                case 0x37: {
                    check(role == ReplaceValue);
                    const auto right = pop(NativeCount);
                    branch(pop(NativeCount) < right);
                    break;
                }
                case 0x44: {
                    check(role == ScalarFill);
                    const auto right = pop(NativeCount);
                    branch(pop(NativeCount) < right);
                    break;
                }
                case 0x2f: case 0x30: case 0x31: case 0x32: case 0x36: {
                    if (op == 0x31 && role == InsertSpanRepeat && frame.count >= 2 &&
                        frame.stack[frame.count - 1].tag == Wide) {
                        const auto right = static_cast<int64_t>(pop_wide());
                        branch(static_cast<int64_t>(pop_wide()) <= right);
                        break;
                    }
                    if (op == 0x36 && (role == ReadArray || role == RepeatCtor || role == CharMemoryCtor ||
                        role == ViewGetter || role == ViewSlice)) {
                        const auto right = pop_wide();
                        branch(pop_wide() <= right);
                        break;
                    }
                    const auto right = pop(Num);
                    const auto left = pop(Num);
                    const auto a = static_cast<int32_t>(left);
                    const auto b = static_cast<int32_t>(right);
                    branch(op == 0x36 ? left <= right : op == 0x2f ? a >= b :
                           op == 0x30 ? a > b : op == 0x32 ? a < b : a <= b);
                    break;
                }
                case 0x33: case 0x35: {
                    if (role == Repeat && op == 0x35) {
                        const auto right = pop_wide();
                        branch(pop_wide() > right);
                        break;
                    }
                    const auto operand = (role == CursorMove || role == AppendCore) && op == 0x33 ? Ref :
                                         role == ViewEqual && op == 0x33 ? TypeObject : Num;
                    const auto right = pop(operand);
                    const auto left = pop(operand);
                    branch(op == 0x33 ? left != right : left > right);
                    break;
                }
                case 0x47:
                    check(role == BoolText);
                    push(Num, pop(BoolAddress) & 0xffu);
                    break;
                case 0x49: {
                    if (role == UInt16Equals) {
                        push(Num, pop(UnitAddress) & 0xffffu);
                        break;
                    }
                    const auto ref = pop(CharRef);
                    push(Num, verify ? 0 : read_unit(ref));
                    break;
                }
                case 0x4a: {
                    check(role == MakeRoom || role == ReplaceChunk);
                    const auto address = pop(IntAddress);
                    check(verify || address == 1);
                    push(Num, verify ? 0 : out_index);
                    break;
                }
                case 0x54: {
                    check(role == MakeRoom || role == ReplaceChunk);
                    const auto value = pop(Num);
                    const auto address = pop(IntAddress);
                    check(verify || address == 1);
                    if (!verify) out_index = value;
                    break;
                }
                case 0x51: {
                    if (role == MakeRoom || role == ReplaceChunk) {
                        const auto value = pop(Ref);
                        const auto address = pop(RefAddress);
                        check(verify || address == 1);
                        if (!verify) out_chunk = value;
                        break;
                    }
                    check(role == SeriesMove);
                    const auto value = pop(Ref);
                    const auto address = pop(CurrentAddress);
                    if (!verify) {
                        valid(address == 1 && value && value <= chunks);
                        part(CursorItem) = value;
                    }
                    break;
                }
                case 0x53: {
                    const auto character = pop(Num);
                    const auto ref = pop(CharRef);
                    if (!verify) {
                        const auto at = writable(ref, 1);
                        staged[at] = static_cast<char16_t>(character);
                    }
                    break;
                }
                case 0x81: {
                    if (role == ReplaceValue) {
                        const auto value = pop(Num);
                        const auto ref = pop(CharRef);
                        check(!frame.count);
                        if (!verify) {
                            valid(ref == references.size() && ref > args[1]);
                            const auto dst = access(ref, 1);
                            const auto base = access(args[1], args[4]);
                            valid(dst.array == base.array && dst.offset >= base.offset &&
                                  dst.offset - base.offset < args[4]);
                            stage_replace_char(dst.array, dst.offset, static_cast<char16_t>(value));
                            references.pop_back();
                        }
                        break;
                    }
                    check(role == ScalarFill);
                    const auto value = pop(Num);
                    const auto ref = pop(CharRef);
                    check(!frame.count);
                    if (!verify) {
                        // Unsafe.Add produced a transient address. It has
                        // no surviving stack/local aliases after stobj.
                        valid(ref == references.size() && ref > args[0]);
                        const auto dst = access(ref, 1);
                        const auto base = access(args[0], args[1]);
                        valid(dst.array == base.array && dst.offset >= base.offset &&
                              dst.offset - base.offset < args[1]);
                        const auto at = writable(ref, 1);
                        staged[at] = static_cast<char16_t>(value);
                        references.pop_back();
                    }
                    break;
                }
                case 0x5a: {
                    if (role == InsertSpanRepeat) {
                        const auto right = static_cast<int64_t>(pop_wide());
                        const auto left = static_cast<int64_t>(pop_wide());
                        push_wide(static_cast<uint64_t>(left * right));
                        break;
                    }
                    if (role == SetLength) {
                        const auto right = pop(Num);
                        push(Num, pop(Num) * right);
                        break;
                    }
                    const auto right = pop(NativeCount);
                    const auto left = pop(NativeCount);
                    if (!verify && right && left > UINT32_MAX / right) fail_at(7, "builder copy length");
                    push(NativeCount, left * right);
                    break;
                }
                case 0x8c:
                    push(BoxedInt, role == GenericComparerEquals ? ((pop(Num) & 0xffffu) | 0x10000u) : pop(Num));
                    break;
                case 0xfe04: {
                    const auto right = static_cast<int32_t>(pop(Num));
                    push(Num, static_cast<int32_t>(pop(Num)) < right);
                    break;
                }
                case 0x66:
                    check(role == ScalarFill);
                    push(NativeCount, ~pop(NativeCount));
                    break;
                case 0x5f: case 0xfe01: case 0xfe03: {
                    const auto tag = role == IsDescriptor ? NativeType : role == ScalarFill ? NativeCount : Num;
                    const auto right = pop(tag);
                    const auto left = pop(tag);
                    if (op == 0x5f) push(tag, left & right);
                    else push(Num, op == 0xfe01 ? left == right : left > right);
                    break;
                }
                case 0x6a:
                    check(role == InsertSpanRepeat);
                    push_wide(static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(pop(Num)))));
                    break;
                case 0x6e: {
                    const bool native = role == ViewGetter && frame.count &&
                                        frame.stack[frame.count - 1].tag == NativeCount;
                    push_wide(pop(native ? NativeCount : Num));
                    break;
                }
                case 0x58: case 0x59: case 0x60: {
                    if (op == 0x58 && role == ReplaceValue) {
                        const auto right = pop(Num);
                        push(NativeCount, pop(NativeCount) + right);
                        break;
                    }
                    if (op == 0x58 && role == ScalarFill) {
                        const auto right = pop(NativeCount);
                        push(NativeCount, pop(NativeCount) + right);
                        break;
                    }
                    if (op == 0x58 && (role == ReadArray || role == RepeatCtor || role == CharMemoryCtor ||
                        ((role == ViewGetter || role == ViewSlice || role == Repeat) && frame.count &&
                         frame.stack[frame.count - 1].tag == Wide))) {
                        const auto right = pop_wide();
                        push_wide(pop_wide() + right);
                        break;
                    }
                    const auto right = pop(Num);
                    const auto left = pop(Num);
                    push(Num, op == 0x58 ? left + right : op == 0x59 ? left - right : left | right);
                    break;
                }
                case 0x5b: {
                    const auto right = static_cast<int32_t>(pop(Num));
                    const auto left = static_cast<int32_t>(pop(Num));
                    if (!verify && !right) fail_at(6, "System.DivideByZeroException");
                    if (!verify && left == INT32_MIN && right == -1) fail_at(6, "System.OverflowException");
                    push(Num, verify ? 0 : static_cast<uint32_t>(left / right));
                    break;
                }
                case 0x69:
                    if (role == InsertSpanRepeat) push(Num, static_cast<uint32_t>(pop_wide()));
                    else push(Num, pop(Extent));
                    break;
                case 0x74: {
                    check(role == ViewGetter);
                    const auto object = pop(Vec);
                    check(verify || (object == output_array && view_class() == edge.type_handle));
                    push(Text, verify ? 0 : source_text);
                    break;
                }
                case 0x75:
                    check(role == ViewEqual);
                    // The only Type objects in this closed graph are RuntimeType.
                    push(TypeObject, pop(TypeObject));
                    break;
                case 0x50:
                    if (role == MakeRoom || role == ReplaceChunk) {
                        const auto address = pop(RefAddress);
                        check(verify || address == 1);
                        push(Ref, verify ? 0 : out_chunk);
                        break;
                    }
                    check(role == ExposedClass);
                    push(TypeObject, pop(ClassPointer));
                    break;
                case 0x72: push(Text, verify ? 0 : strings->create(edge.text)); break;
                case 0xd0:
                    if (!verify && (role == Worker || role == StringTypeHandle)) array_type = edge.type_handle;
                    push(Handle, edge.type_handle);
                    break;
                case 0xe0:
                    if (role == Repeat) push_wide(pop(Num));
                    else push(NativeCount, pop(Num));
                    break;
                case 0xd3: {
                    const auto value = pop(Num);
                    if (role == BufferMove || role == AppendRef || role == Substring ||
                        role == Snapshot || role == InternalSlice || role == ScalarFill || role == ReplaceValue)
                        push(NativeCount, value);
                    else {
                        check(role == IsDescriptor || (role == GetValue && (verify || !value)));
                        push(NativeType, value);
                    }
                    break;
                }
                case 0xfe1c: push(Num, plan.byte_allocation() ? sizeof(uint8_t) : sizeof(char16_t)); break;
                case 0x7e:
                    if (role == ComparerDefault && edge.field == ComparerField) {
                        push(Comparer, 1);
                        break;
                    }
                    check(role == Snapshot && edge.field == EmptyString);
                    push(Text, verify ? 0 : strings->symbol(u""));
                    break;
                case 0x7b: case 0x7c: case 0x7d: {
                    const auto field = edge.field;
                    const bool store = op == 0x7d;
                    if (field == AuxData || field == ComponentFlags) {
                        const auto type = pop(TableAddress);
                        check(verify || type == view_class());
                        if (field == AuxData) push(AuxiliaryAddress, type);
                        else push(Num, 0x80000000u); // Component-size flag for strings and SZ arrays.
                    } else if (field == ClassData) {
                        push(ClassSlot, pop(AuxiliaryAddress));
                    } else if (field == ParamName) {
                        const auto name = pop(Text);
                        const auto error = pop(ExceptionObject);
                        check(verify || error == NamedRange);
                        if (!verify) outcome.parameter = name;
                    } else if (field >= CursorFirst) {
                        const auto owner = cursor_owner(field);
                        const auto tag = cursor_tag(field);
                        const auto value = store ? pop(tag) : 0u;
                        const auto address = pop(owner);
                        if (owner == ExceptionObject)
                            check(verify || address == InvalidCtor || address == NamedRange || address == SimpleRange);
                        else check(verify || address == 1);
                        if (op == 0x7c) {
                            check(field == CursorItem && role == CursorMove);
                            push(CurrentAddress, address);
                        } else if (!store) {
                            push(tag, verify ? 0 : part(field));
                        } else if (!verify) {
                            part(field) = value;
                            if (field == ErrorText) outcome.message = value;
                            if (field == ErrorResult) {
                                if (bounds) bounds->hresult = value;
                                else cursor->hresult = value;
                            }
                        }
                    } else if (field == FirstChar || field == StringCount) {
                        const auto text = pop(Text);
                        const bool input = role == InternalSlice && text == receiver;
                        check(verify || (text && (input || text == source_text)));
                        if (field == FirstChar) push(CharRef, verify ? 0 : borrow(input ? 1u : 0u));
                        else push(Num, verify ? 0 : limit(0));
                    } else if (field == RawAddress) {
                        if (store) {
                            const auto raw = pop(NativeType);
                            pop(NativeAddress);
                            if (!verify) native_value = raw;
                        } else push(NativeType, pop(NativeAddress));
                    } else if (field == TableFlags) {
                        const auto table = pop(NativeType);
                        check(verify || (table && table == plan.character_type));
                        // The VM projects the category bits of the validated
                        // primitive value type. MethodTable IL applies its mask.
                        push(Num, 0x00040000u);
                    } else if (field == ReadData || field == ReadCount || field == WriteData || field == WriteCount) {
                        const bool data = field == ReadData || field == WriteData;
                        const auto tag = data ? CharRef : Num;
                        const auto value = store ? pop(tag) : 0u;
                        const auto span = pop(field == ReadData || field == ReadCount ? ReadAddress : WriteAddress);
                        if (store) {
                            if (!verify) {
                                auto& descriptor = view(span);
                                if (data) descriptor.reference = value;
                                else {
                                    access(descriptor.reference, value);
                                    descriptor.length = value;
                                }
                            }
                        } else {
                            push(tag, verify ? 0 : data ? view(span).reference : view(span).length);
                        }
                    } else if (field == RawType) {
                        const auto type = pop(TypeObject);
                        check(verify || (type && type == (role == GetNative ? plan.character_type : array_type)));
                        push(NativeType, type);
                    } else if (field == TypeValue) {
                        if (store) {
                            const auto type = pop(TypeObject);
                            pop(HandleAddress);
                            if (!verify) handle_value = type;
                        } else push(TypeObject, pop(HandleAddress));
                    } else if (field == Address) {
                        const auto value = pop(CellPointer);
                        pop(StackAddress);
                        if (!verify) stack_value = value;
                    } else {
                        const auto tag = field == Chars ? Vec : field == Previous ? Ref : Num;
                        const auto value = store ? pop(tag) : 0u;
                        const auto object = pop(Ref);
                        if (!verify && !object) fail_at(6, "System.NullReferenceException");
                        if (is_reading() || is_replacing()) {
                            check(!store && field <= Maximum);
                            Fields values{};
                            if (!verify) {
                                const auto layout = storage->chunk_layout(receiver, object);
                                values = {object, object - 1, layout.length, layout.offset, layout.maximum};
                            }
                            push(tag, values[field]);
                            break;
                        }
                        if (is_inserting()) {
                            if (verify) {
                                if (!store) push(tag, 0);
                                break;
                            }
                            auto& node = chunk_node(object);
                            if (!store) {
                                const uint32_t out = field == Chars ? object : field == Previous ? node.prev :
                                    field == Used ? node.length : field == Offset ? node.offset : node.maximum;
                                push(tag, out);
                            } else {
                                if (field == Chars) valid(value == object);
                                else if (field == Previous) node.prev = value;
                                else if (field == Used) node.length = value;
                                else if (field == Offset) node.offset = value;
                                else node.maximum = value;
                                insert_dirty = true;
                            }
                            break;
                        }
                        if (is_appending_builder() && !verify && object == source_builder_ref) {
                            check(!store && (field == Offset || field == Used));
                            const auto layout = storage->chunk_layout(source_builder, source_chunks);
                            push(tag, field == Offset ? layout.offset : layout.length);
                            break;
                        }
                        if (plan.resizing() && !verify && object > 2) {
                            check(!store && (role == SetLength || role == FindChunk));
                            push(tag, prior(object)[field]);
                            break;
                        }
                        check(verify || object == 1 || (object == 2 && cloned));
                        auto& fields = object == 1 ? current : copy;
                        if (!store) push(tag, fields[field]);
                        else if (!verify) {
                            check((role == Copy) == (object == 2));
                            fields[field] = value;
                        }
                    }
                    break;
                }
                case 0x8d: {
                    const auto count = pop(Num);
                    if (role == SeriesCtor) {
                        if (!verify) {
                            valid(count && count == chunks && series().empty());
                            if (count > options->budget - outcome.result.steps)
                                fail_at(7, "builder cursor array budget");
                            series().resize(count);
                        }
                        push(SeriesArray, 1);
                    } else push(Vec, verify ? 0 : allocate(count));
                    break;
                }
                case 0x8e: {
                    if (role == SeriesMove) {
                        const auto array = pop(SeriesArray);
                        check(verify || array == 1);
                        push(Extent, verify ? 0 : static_cast<uint32_t>(series().size()));
                        break;
                    }
                    const auto array = pop(Vec);
                    if (role == ViewGetter) {
                        check(verify || (array == output_array && !source_text && bounds->present));
                        push(Extent, verify ? 0 : limit(0));
                        break;
                    }
                    if (is_reading() || is_replacing()) {
                        if (!verify && !array) fail_at(6, "System.NullReferenceException");
                        push(Extent, verify ? 0 : limit(array == output_array ? 0 : array));
                        break;
                    }
                    if (role == AppendArray || role == AppendPart || role == InsertArray || role == InsertPart) {
                        if (!verify && !array) fail_at(6, "System.NullReferenceException");
                        check(verify || array == active_input_array());
                        push(Extent, verify ? 0 : limit(0));
                        break;
                    }
                    if (is_inserting()) {
                        if (!verify && !array) fail_at(6, "System.NullReferenceException");
                        push(Extent, verify ? 0 : limit(array));
                        break;
                    }
                    if (plan.resizing()) {
                        check(verify || array);
                        push(Extent, verify ? 0 : limit(array));
                        break;
                    }
                    check(verify || array == 1 || (array == 2 && replacement));
                    push(Extent, array == 1 ? extent : replacement);
                    break;
                }
                case 0x8f: {
                    const auto offset = pop(Num);
                    const auto array = pop(Vec);
                    if (!verify && !array) fail_at(6, "System.NullReferenceException");
                    check((role == AppendPart || role == InsertPart) &&
                          (verify || array == active_input_array()));
                    if (!verify && offset >= limit(0)) fail_at(6, "System.IndexOutOfRangeException");
                    push(CharRef, verify ? 0 : borrow(0, offset));
                    break;
                }
                case 0x93: {
                    check(role == MakeRoom);
                    const auto offset = pop(Num);
                    const auto array = pop(Vec);
                    uint32_t value = 0;
                    if (!verify) {
                        if (!array) fail_at(6, "System.NullReferenceException");
                        auto& buf = chunk_chars(array);
                        if (offset >= buf.size()) fail_at(6, "System.IndexOutOfRangeException");
                        value = buf[offset];
                    }
                    push(Num, value);
                    break;
                }
                case 0x9a: case 0xa2: {
                    const bool write = op == 0xa2;
                    check(role == (write ? SeriesCtor : SeriesMove));
                    const auto value = write ? pop(Ref) : 0u;
                    const auto at = pop(Num);
                    const auto array = pop(SeriesArray);
                    if (!verify) {
                        valid(array == 1);
                        if (at >= series().size()) fail_at(6, "System.IndexOutOfRangeException");
                        if (write) {
                            valid(value && value <= chunks && !series()[at]);
                            series()[at] = value;
                            ++initialized;
                        }
                    }
                    if (!write) push(Ref, verify ? 0 : series()[at]);
                    break;
                }
                case 0x9d: {
                    const auto value = pop(Num);
                    const auto offset = pop(Num);
                    const auto array = pop(Vec);
                    if (role == MakeRoom) {
                        if (!verify) {
                            if (!array) fail_at(6, "System.NullReferenceException");
                            auto& buf = chunk_chars(array);
                            if (offset >= buf.size()) fail_at(6, "System.IndexOutOfRangeException");
                            buf[offset] = static_cast<char16_t>(value);
                            insert_dirty = true;
                        }
                        break;
                    }
                    check(role == Append || role == WithExpansion);
                    if (!verify) {
                        check(!vector && array == current[Chars] && (array == 1 || array == 2));
                        if (offset >= (array == 1 ? extent : replacement))
                            fail_at(6, "System.IndexOutOfRangeException");
                        vector = array;
                        index = offset;
                        unit = static_cast<char16_t>(value);
                    }
                    break;
                }
                case 0x28: case 0x6f: case 0x73: {
                    const auto target = edge.target;
                    const auto& callee = *plan.bodies.at(target).fn.method;
                    const auto& contract = rule(target);
                    const bool ctor = op == 0x73 && managed(target);
                    Arguments values{};
                    for (size_t i = contract.args.size(); i > (ctor ? 1u : 0u); --i) {
                        const auto tag = target == ObjectCtor && role == SeriesCtor ? SeriesRef :
                                         target == ObjectCtor && role == FaultInit ? ExceptionObject :
                                         contract.args[i - 1];
                        values[i - 1] = pop(tag);
                    }
                    if (target == PrefixCopy) {
                        if (!verify) copy_prefix(method, ins, depth, values);
                        break;
                    }
                    if (target == ByteMove) {
                        if (!verify) move_text(method, ins, depth, values);
                        break;
                    }
                    const auto result = ctor ? constructed(target) : contract.result;
                    uint32_t value = 0;
                    if (!verify) {
                        if (depth >= options->max_depth) fail_at(7, "StringBuilder call depth");
                        const ir::Instruction call{ir::Op::Call, il, 0, 0, 1, target, ins.operand};
                        if (options->on_safepoint) options->on_safepoint(options->user, method, call, depth);
                        if (options->on_call) options->on_call(options->user, method, call, callee);
                        if (target == Allocate && role == SetLength) rebuilding = true;
                        if ((target >= VirtualEqual && target <= SpanReference) || target == AsManager)
                            fail_at(5, "unsupported character view owner");
                        if (target >= ReferenceMove && target <= Subclass)
                            fail_at(5, "non-primitive branch in Char graph");
                        if (target == AsOther || target == BitCastOther ||
                            target == ReplaceValueOther || target == ReplaceFallback)
                            fail_at(5, "non-Char branch in Replace graph");
                        if (!managed(target)) {
                            event(ins, callee, "service");
                            value = service(target, values, frame);
                        } else {
                            if (ctor && (result == ReadSpan || result == WriteSpan)) values[0] = new_view();
                            if (ctor && (target == CursorCtor || target == SeriesCtor || target == CharMemoryCtor))
                                values[0] = 1;
                            if (ctor && target == ViewCtor) values[0] = 1;
                            if (ctor && (target == InvalidCtor || target == NamedRange || target == SimpleRange))
                                values[0] = target;
                            if (ctor && target == Copy) {
                                check(!cloned);
                                cloned = true;
                                values[0] = 2;
                            }
                            if (ctor && target == MakeChunk) {
                                check(!cloned);
                                cloned = true;
                                values[0] = chunks + 1;
                                if (chunk_nodes.size() <= chunks + 1) chunk_nodes.resize(chunks + 2);
                                chunk_nodes[chunks + 1] = {};
                                chunk_nodes[chunks + 1].loaded = true;
                            }
                            if (op == 0x6f && !ins.constraint && !values[0])
                                fail_at(6, "System.NullReferenceException");
                            event(ins, callee, "enter");
                            try {
                                value = target == AppendText ? append_text(values, depth + 1) :
                                        (role == AppendCore && target == Substring) ? run_substring(values, depth + 1) :
                                        (role == AppendCore && target == ChunkCopy) ? copy_from_builder(values, depth + 1) :
                                                              run(target, values, depth + 1);
                            } catch (const ir::Error&) {
                                event(ins, callee, "unwind");
                                throw;
                            }
                            event(ins, callee, "return");
                            if (ctor) value = target == HandleCtor ? handle_value :
                                target == StackCtor ? stack_value : target == NativeCtor ? native_value : values[0];
                        }
                    }
                    if (result != Nil) push(result, value);
                    break;
                }
                case 0x7a: {
                    const auto exception = pop(ExceptionObject);
                    check(!frame.count);
                    if (!verify) {
                        event(ins, method, "throw");
                        check(exception == Range || exception == DefaultRange || exception == Memory ||
                              exception == Mismatch || exception == Argument || exception == ActualCtor ||
                              exception == NullCtor || exception == InvalidCtor ||
                              exception == NamedRange || exception == SimpleRange);
                        fail_at(6, exception == InvalidCtor ? "System.InvalidOperationException" :
                                   exception == Memory ? "System.OutOfMemoryException" :
                                   exception == Mismatch ? "System.ArrayTypeMismatchException" :
                                   exception == NullCtor ? "System.ArgumentNullException" :
                                   exception == Argument ? "System.ArgumentException" :
                                                           "System.ArgumentOutOfRangeException");
                    }
                    next = false;
                    break;
                }
                case 0x2a: {
                    const auto result = spec.result == Nil ? 0u : pop(spec.result);
                    check(!frame.count);
                    if (!verify) return result;
                    next = false;
                    break;
                }
                default: fail_at(5, "unsupported StringBuilder instruction");
                }
            } catch (const StorageError& error) {
                fail_at(error.status, error.reason);
            } catch (const std::bad_alloc&) {
                fail_at(7, "StringBuilder storage limit");
            }
            if (verify && next) merge(pc);
        }
        if (verify) {
            for (size_t i = 0; i < incoming.size(); ++i) {
                const bool excluded = (role == ScalarFill && i >= 4 && i < code[3].target) ||
                                      (role == ReplaceValue && ((i >= 2 && i < 6) || i >= code[5].target));
                check(incoming[i].reached != excluded);
            }
        }
        if (!verify) fail_at(3, "missing StringBuilder return");
        return 0;
    }

    // A nested public call owns its staged writes. Publish on its return,
    // even if a later call in the enclosing method eventually unwinds.
    uint32_t append_text(const Arguments& args, uint32_t depth) {
        valid(args[0] == (receiver ? 1u : 0u));
        Execution child{plan, storage, strings, receiver, options, trace};
        child.text_only_mode = true;
        child.outcome.result.steps = outcome.result.steps;
        try {
            child.invoke(AppendText, args[1], 0, 0, depth);
        } catch (...) {
            outcome = child.outcome;
            throw;
        }
        outcome = child.outcome;
        self_appended = true;
        return args[0];
    }

    uint32_t run_substring(const Arguments& args, uint32_t depth) {
        valid(args[0] == (receiver ? 1u : 0u) && receiver);
        Execution child{plan, storage, strings, receiver, options, trace};
        child.reading_mode = true;
        child.returning_text = true;
        child.chunks = storage->chunk_count(receiver);
        child.outcome.result.steps = outcome.result.steps;
        uint32_t result = 0;
        try {
            result = child.run(Substring, {child.chunks, args[1], args[2]}, depth);
        } catch (...) {
            outcome = child.outcome;
            throw;
        }
        outcome = child.outcome;
        valid(result == child.source_text && child.staged.size() == args[2]);
        return strings->create(child.staged);
    }

    uint32_t copy_from_builder(const Arguments& args, uint32_t depth) {
        valid(args[0] == source_builder_ref && source_builder && source_chunks);
        const auto& span = view(args[2]);
        const auto count = args[3];
        valid(span.length == count);
        std::u16string scratch(count, 0);
        Execution child{plan, storage, strings, source_builder, options, trace};
        child.reading_mode = true;
        child.chunks = source_chunks;
        child.window = scratch;
        child.outcome.result.steps = outcome.result.steps;
        const auto span_id = child.new_view();
        child.view(span_id) = {child.borrow(0), count};
        try {
            (void)child.run(ChunkCopy, {source_chunks, args[1], span_id, count}, depth);
        } catch (...) {
            outcome = child.outcome;
            throw;
        }
        outcome = child.outcome;
        const auto base = writable(span.reference, count);
        size_t written = 0;
        for (const auto& w : child.outcome.writes) {
            valid(w.offset <= count && w.units.size() <= count - w.offset);
            std::copy(w.units.begin(), w.units.end(), staged.begin() + base + w.offset);
            written += w.units.size();
        }
        valid(written == count);
        return 0;
    }

    void replace_chars(uint32_t old_ch, uint32_t new_ch, uint32_t start, uint32_t count) {
        chunks = receiver ? storage->chunk_count(receiver) : 0;
        Arguments args{chunks, static_cast<char16_t>(old_ch), static_cast<char16_t>(new_ch), start, count};
        const auto result = run(plan.root, args, 1);
        valid(result == chunks);
        if (!replace_chunks.empty()) {
            std::vector<Builders::ChunkEdit> edits;
            edits.reserve(replace_chunks.size());
            for (auto& entry : replace_chunks)
                edits.push_back({entry.first, 0, std::move(entry.second)});
            storage->publish_replace(receiver, edits);
        }
    }

    void insert_chars(uint32_t at, uint32_t second, uint32_t third, uint32_t fourth) {
        chunks = receiver ? storage->chunk_count(receiver) : 0;
        const size_t before_length = receiver ? storage->contents(receiver).size() : 0;
        Arguments args{chunks, at, second, third, fourth};
        if (plan.root == InsertChar) {
            char_storage = static_cast<char16_t>(second);
            window = std::u16string_view(&char_storage, 1);
            args[2] = char_storage;
        } else if (plan.root == InsertText || plan.root == InsertRepeat) {
            source_text = second;
        } else if (plan.root == InsertArray || plan.root == InsertPart) {
            valid(window.size() <= INT32_MAX && (second || window.empty()));
            args[2] = second ? insert_input_array : 0u;
        } else if (plan.root == InsertView) {
            valid(window.size() <= INT32_MAX && (second || window.empty()));
            args[2] = new_view();
            view(args[2]) = {borrow(0), limit(0)};
        }
        const auto result = run(plan.root, args, 1);
        valid(result == chunks);
        if (!receiver || !insert_dirty) return;
        const auto& tail = chunk_node(chunks);
        const auto expected_length = tail.offset + tail.length;
        valid(expected_length >= before_length && tail.maximum == storage->chunk_layout(receiver, chunks).maximum);
        std::vector<uint32_t> order;
        uint32_t cur = chunks;
        while (cur) {
            valid(order.size() <= chunks + 1);
            order.push_back(cur);
            cur = chunk_node(cur).prev;
        }
        std::reverse(order.begin(), order.end());
        std::vector<Builders::InsertedChunk> committed;
        committed.reserve(order.size());
        for (const auto chunk_id : order) {
            const auto& node = chunk_node(chunk_id);
            valid(node.maximum == tail.maximum && node.length <= node.capacity);
            std::u16string text;
            if (node.chars_loaded) {
                text.assign(node.chars.data(), node.length);
            } else {
                const auto existing = storage->chunk(receiver, chunk_id);
                valid(existing.size() == node.length);
                text.assign(existing.begin(), existing.end());
            }
            committed.push_back({node.offset, node.length, node.capacity, std::move(text)});
        }
        storage->publish_insert(receiver, committed, replacement, expected_length);
    }

    void append_bool(uint32_t value) {
        const auto self = receiver ? 1u : 0u;
        const auto result = run(AppendBool, {self, value & 0xffu}, 1);
        valid(result == self);
    }

    void append_memory() {
        valid(bounds != nullptr && bounds->start <= bounds->extent &&
              bounds->count <= bounds->extent - bounds->start);
        valid(bounds->present || (!bounds->extent && !bounds->text));
        source_text = bounds->text;
        part(MemoryItems) = bounds->present ? output_array : 0u;
        part(MemoryIndex) = bounds->start;
        part(MemoryLength) = bounds->count;
        if (receiver) {
            const auto position = storage->chunk_count(receiver);
            const auto tail = storage->chunk_layout(receiver, position);
            extent = tail.capacity;
            original = {1, position > 1 ? 3u : 0u, tail.length, tail.offset, tail.maximum};
            current = original;
        }
        const auto self = receiver ? 1u : 0u;
        const auto result = run(AppendMemory, {self, 1u}, 1);
        if (!receiver && !result && !bounds->count) return;
        const bool replaced = replacement != 0;
        auto saved = original;
        if (replaced) saved[Used] = extent;
        if (result != 1 || current[Chars] != (replaced ? 2u : 1u) ||
            replaced != cloned || (cloned && copy != saved) ||
            current[Previous] != (cloned ? 2u : original[Previous]))
            throw StorageError{3, "invalid StringBuilder.Append alias"};
        valid(!vector && staged.size() == bounds->count);
        storage->publish_text(receiver,
            {current[Offset], current[Used], replaced ? replacement : extent, current[Maximum]}, staged, replaced);
    }

    void append_builder(uint32_t other_id, uint32_t start, uint32_t count) {
        source_builder = other_id;
        source_chunks = other_id ? storage->chunk_count(other_id) : 0u;
        if (receiver) {
            const auto position = storage->chunk_count(receiver);
            const auto tail = storage->chunk_layout(receiver, position);
            extent = tail.capacity;
            original = {1, position > 1 ? 3u : 0u, tail.length, tail.offset, tail.maximum};
            current = original;
        }
        const auto self = receiver ? 1u : 0u;
        const auto other_ref = !other_id ? 0u : other_id == receiver ? self : source_builder_ref;
        const auto result = run(plan.root, {self, other_ref, start, count}, 1);
        valid(result == self);
        if (!receiver || self_appended || (staged.empty() && !replacement)) return;
        const bool replaced = replacement != 0;
        auto saved = original;
        if (replaced) saved[Used] = extent;
        if (current[Chars] != (replaced ? 2u : 1u) ||
            replaced != cloned || (cloned && copy != saved) ||
            current[Previous] != (cloned ? 2u : original[Previous]))
            throw StorageError{3, "invalid StringBuilder.Append alias"};
        valid(!vector);
        storage->publish_text(receiver,
            {current[Offset], current[Used], replaced ? replacement : extent, current[Maximum]}, staged, replaced);
    }

    void read_chunks(uint32_t first, uint32_t second, uint32_t third, uint32_t fourth) {
        chunks = receiver ? storage->chunk_count(receiver) : 0;
        Arguments args{chunks, first, second, third, fourth};
        if (!plan.returns_text()) {
            valid(window.size() <= INT32_MAX && (second || window.empty()));
            if (plan.root == ChunkCopy) {
                args[2] = new_view();
                view(args[2]) = {borrow(0), limit(0)};
            } else args[2] = second ? output_array : 0;
        }
        const auto result = run(plan.root, args, 1);
        if (plan.returns_text()) {
            const auto length = plan.root == Snapshot ? storage->contents(receiver).size() : second;
            if (!source_text) {
                valid(plan.root == Snapshot && !length && result == strings->symbol(u""));
                outcome.text = result;
            } else {
                valid(result == source_text && staged.size() == length);
                outcome.text = strings->create(staged);
            }
        }
    }

    void invoke(Role role, uint32_t item, uint32_t start, uint32_t count, uint32_t depth) {
        Arguments args{receiver ? 1u : 0u, plan.text() ? item : static_cast<char16_t>(item), start, count};
        if (plan.borrowed()) {
            valid(window.size() <= INT32_MAX && (item || window.empty()));
            if (role == AppendView) {
                args[1] = new_view();
                view(args[1]) = {borrow(0), limit(0)};
            } else {
                args[1] = item ? input_array : 0;
            }
        }
        if (role == Line || role == LineText) {
            valid(run(role, args, depth) == args[0]);
            return;
        }
        if (receiver) {
            const auto position = storage->chunk_count(receiver);
            if (plan.resizing()) chunks = position;
            const auto tail = storage->chunk_layout(receiver, position);
            extent = tail.capacity;
            const auto prior_chunk = plan.resizing() ? previous(position) : position > 1 ? 3u : 0u;
            original = {1, prior_chunk, tail.length, tail.offset, tail.maximum};
            current = original;
        }
        if (plan.resizing()) {
            if (role == Repeat) args[1] = static_cast<char16_t>(item);
            const auto output = run(role, args, depth);
            valid(output == (role == SetLength ? 0 : args[0]));
            if (receiver) commit_resize();
            return;
        }
        if (plan.text()) source_text = item;
        const auto result = run(role, args, depth);
        if (!receiver && !result && plan.text() && !item) return;
        const bool replaced = replacement != 0;
        auto saved = original;
        if (replaced && plan.text()) saved[Used] = extent;
        if (result != 1 || current[Chars] != (replaced ? 2u : 1u) ||
            replaced != cloned || (cloned && copy != saved) ||
            current[Previous] != (cloned ? 2u : original[Previous]))
            throw StorageError{3, "invalid StringBuilder.Append alias"};
        if (plan.text()) {
            const auto expected = plan.sliced() ? count : (item ? limit(0) : 0u);
            valid(!vector && staged.size() == expected);
            storage->publish_text(receiver,
                {current[Offset], current[Used], replaced ? replacement : extent, current[Maximum]}, staged, replaced);
            return;
        }
        valid(vector == current[Chars]);
        storage->publish_tail(receiver,
            {current[Offset], current[Used], replaced ? replacement : extent, current[Maximum]}, index, unit, replaced);
    }
};

LinkedBuilderAppend::Program::Program(const Module& module, const Method& entry, Role initial)
    : core(module), root(initial) {
    Binder{*this, module, module.tables}.build(entry);
    for (unsigned i = 0; i < Count; ++i) {
        const auto role = static_cast<Role>(i);
        if (uses(role) && managed(role)) Execution{*this}.run(role, {}, 1);
    }
}

LinkedBuilderAppend::LinkedBuilderAppend(const Module& core, const Method& target)
    : program_(std::make_shared<Program>(core, target)) {}

const Method& LinkedBuilderAppend::target() const { return *program_->bodies[program_->root].fn.method; }
Kind LinkedBuilderAppend::input() const {
    const auto& parameters = call_signature().parameters;
    return parameters.size() == 1 ? parameters.front().kind : Kind::Void;
}
const Signature& LinkedBuilderAppend::call_signature() const { return program_->entry_signature; }
const Image& LinkedBuilderAppend::image() const { return program_->core.image; }
size_t LinkedBuilderAppend::bytes() const { return program_->bytes; }
bool LinkedBuilderAppend::overwrites() const { return program_->replacing(); }
bool LinkedBuilderAppend::mutates_chunks() const { return program_->inserting(); }
bool LinkedBuilderAppend::reads_memory() const { return program_->appending_memory(); }

LinkedBuilderAppend::Outcome LinkedBuilderAppend::execute(Builders& storage, StringPool& strings,
        uint32_t receiver, uint32_t item, const interp::Options& options, Trace* trace,
        uint32_t start, uint32_t count, std::u16string_view borrowed, uint32_t fourth,
        Cursor* cursor, Bounds* bounds) const {
    Program::Execution execution{*program_, &storage, &strings, receiver, &options, trace};
    execution.window = borrowed;
    auto& result = execution.outcome.result;
    try {
        if (program_->projection()) {
            execution.bounds = bounds;
            execution.project(item, start);
        } else if (program_->cursor()) {
            execution.cursor = cursor;
            execution.enumerate();
        } else if (program_->replacing()) {
            execution.replace_chars(item, start, count, fourth);
        } else if (program_->inserting()) {
            execution.insert_chars(item, start, count, fourth);
        } else if (program_->appending_builder()) {
            execution.append_builder(item, start, count);
        } else if (program_->appending_memory()) {
            execution.bounds = bounds;
            execution.append_memory();
        } else if (program_->appending_bool()) {
            execution.append_bool(item);
        } else if (program_->reading()) execution.read_chunks(item, start, count, fourth);
        else execution.invoke(program_->root, item, start, count, 1);
    } catch (const ir::Error& error) {
        result.status = error.status;
        result.method = &image().methods.at((error.token & Program::mask) - 1);
        result.image = &image();
        result.il_offset = error.il_offset;
        result.reason = error.reason;
    } catch (const StorageError& error) {
        result.status = error.status;
        result.method = &target();
        result.image = &image();
        result.reason = error.reason;
    }
    return std::move(execution.outcome);
}

LinkedInternalSubstring::LinkedInternalSubstring(const Module& core, const Method& method)
    : program_(std::make_shared<LinkedBuilderAppend::Program>(
          core, method, LinkedBuilderAppend::Program::InternalSlice)) {}

const Method& LinkedInternalSubstring::target() const { return *program_->bodies[program_->root].fn.method; }
size_t LinkedInternalSubstring::bytes() const { return program_->bytes; }

uint32_t LinkedInternalSubstring::run(StringPool& pool, uint32_t text, uint32_t start, uint32_t length,
                                uint64_t& remaining, uint32_t depth, Trace* trace) const {
    using Program = LinkedBuilderAppend::Program;
    const auto size = pool.text(text).size();
    if (!text || text == UINT32_MAX || !length || start > size || length > size - start)
        throw StorageError{3, "invalid internal substring bounds"};
    pool.check_length(length);
    interp::Options options;
    options.budget = remaining;
    options.max_depth = depth;
    Program::Execution execution{*program_, nullptr, &pool, text, &options, trace};
    execution.slice_start = start;
    execution.slice_length = length;
    uint32_t value = 0;
    try {
        value = execution.run(Program::InternalSlice, {text, start, length}, 1);
    } catch (...) {
        remaining -= execution.outcome.result.steps;
        throw;
    }
    remaining -= execution.outcome.result.steps;
    if (!execution.transferred || value != execution.source_text || value != UINT32_MAX)
        throw StorageError{3, "incomplete internal substring"};
    return pool.publish(std::move(execution.staged));
}

LinkedStreamArray::LinkedStreamArray(const Module& core, const Method& method) : method_(method) {
    if (method.type == "System.Array" && method.name == "Empty") {
        empty_ = std::make_unique<LinkedArrayEmpty>(core, method.token, core.owners.at(method.token), Kind::ByteArray);
    } else {
        using Program = LinkedBuilderAppend::Program;
        allocation_ = std::make_shared<Program>(core, method, Program::Allocate);
    }
}

size_t LinkedStreamArray::bytes() const {
    return empty_ ? empty_->bytes() : allocation_->bytes;
}

uint32_t LinkedStreamArray::run(uint32_t length, const Allocate& issue, uint64_t& remaining,
                                uint32_t depth, Trace* trace) const {
    if (!allocation_ || !length || length > INT32_MAX)
        throw StorageError{3, "invalid stream array allocation"};
    interp::Options options;
    options.budget = remaining;
    options.max_depth = depth;
    using Program = LinkedBuilderAppend::Program;
    Program::Execution execution{*allocation_, nullptr, nullptr, 0, &options, trace, &issue};
    execution.extent = length;
    uint32_t result = 0;
    try {
        result = execution.run(Program::Allocate, {length, 0}, 1);
    } catch (...) {
        remaining -= execution.outcome.result.steps;
        throw;
    }
    remaining -= execution.outcome.result.steps;
    if (!result || result != execution.replacement) throw StorageError{3, "invalid stream array result"};
    return result;
}
