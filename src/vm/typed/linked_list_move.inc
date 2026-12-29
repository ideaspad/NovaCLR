// Array.Copy admits closed Int32, validated value and local reference SZArrays.
// The text entry borrows distinct UTF-16 buffers at SpanHelpers.Memmove.
// The method-table projection sends GC slots only to the checked barrier
// graph. Array interior references carry logical owner and offset only.
struct LinkedListItem::ArrayMove {
    enum Op : uint8_t {
        Copy, Same, Vector, Length, Contains, Move, Pin, Prefix, Alignment,
        Clear, ClearRange, ArrayData, Wipe, ZeroPin, Bulk, Batch, ClearRefs, ThrowIndex, Constrained,
        MatrixRank, BodyCount,
        Table, Raw, Offset, Distance, Equal, AddSize, AddInt, Read, Write, Pointer, QCall,
        Component, Flags, BaseSize, ArrayLength, Data, RawHeader, HeaderData, ZeroImport,
        BulkInternal, FastPoll, AsNative, AddNative, AddNativeInt, IndexCtor, AsBounds, AddDimension
    };
    struct Edge {
        Op op;
        const Method* method;
        uint8_t width = 0;
    };
    std::array<Function, BodyCount> bodies{};
    std::map<uint32_t, Edge> edges;
    uint32_t raw_type = 0;
    uint32_t table_type = 0;
    uint32_t header_type = 0;
    uint32_t block16 = 0, block64 = 0;

    size_t bytes() const {
        size_t size = 0;
        for (const auto& fn : bodies) if (fn.method) size += fn.method->il_size;
        return size;
    }

    struct Binder {
        ArrayMove& plan;
        const Module& core;
        metadata::MethodSignatureReader reader;
        const metadata::Tables& t;

        Binder(ArrayMove& output, const Module& module)
            : plan(output), core(module), reader(core.pe, core.tables), t(core.tables) {}

        bool named(uint32_t type, std::string_view name) const {
            const auto cls = core.classes.find(type);
            return cls != core.classes.end() && !cls->second.generic && !cls->second.enclosing &&
                   !cls->second.initializer && t.string(t.get(2, type & mask, 1)) == name &&
                   t.string(t.get(2, type & mask, 2)) == "System.Runtime.CompilerServices";
        }

        void type(uint32_t& slot, uint32_t token, std::string_view name) {
            require(named(token, name) && (!slot || token == slot), "unexpected array projection");
            slot = token;
        }

        bool table_pointer(const metadata::TypeNode& node) {
            if (node.kind != E::Pointer || node.children.size() != 1 ||
                node.children[0].kind != E::ValueType) return false;
            type(plan.table_type, node.children[0].type_token, "MethodTable");
            return true;
        }

        void body(Op op, const Method& method) {
            auto& fn = plan.bodies.at(op);
            if (fn.method) {
                require(fn.method == &method, "ambiguous array body");
                return;
            }
            const auto header = core.pe.method_body(method.rva, t.offset(6, method.token & mask, 0),
                                                   {t.count(1), t.count(2), t.count(27)});
            require(!method.has_sections && !header.has_sections && header.il.offset == method.il_offset &&
                    header.il.size == method.il_size && method.il_size && method.il_size <= 512 &&
                    header.local_signature == method.local_signature && header.max_stack == method.max_stack &&
                    method.max_stack <= stack_limit && !(method.impl_flags & ~0x0348u),
                    "unsupported array copy frame");
            const auto count = op == Copy || op == Wipe ? 5u : op == Move || op == Prefix ? 4u : op == Pin ? 3u :
                               op == Clear ? 2u : op == ClearRange ? 8u : op == ZeroPin ? 1u : 0u;
            require(method.local_count == count && (count ? method.local_signature >> 24 == 17 :
                    !method.local_signature), "array copy local count");
            if (count) {
                const auto sig = t.blob(t.get(17, method.local_signature & mask, 0));
                const auto locals = metadata::decode_local_signature_tree(core.image.bytes.data() + sig.offset,
                    sig.size, sig.offset, {t.count(2), t.count(1), 0, 0});
                const auto byte = [](const metadata::TypeNode& node, E kind) {
                    return node.kind == kind && node.children.size() == 1 && node.children[0].kind == E::U1;
                };
                const auto pinned = [&](const metadata::TypeNode& node) {
                    return node.kind == E::Pinned && node.children.size() == 1 && byte(node.children[0], E::ByRef);
                };
                require(locals.size() == count, "array copy locals mismatch");
                if (op == Clear) {
                    require(locals[0].kind == E::NativeUInt && byte(locals[1], E::ByRef),
                            "unexpected array clear locals");
                } else if (op == ClearRange) {
                    require(byte(locals[0], E::ByRef) && locals[1].kind == E::I4 && table_pointer(locals[2]) &&
                            locals[3].kind == E::I4 && locals[4].kind == E::NativeUInt && byte(locals[5], E::ByRef) &&
                            locals[6].kind == E::NativeUInt && locals[7].kind == E::I4,
                            "unexpected range clear locals");
                } else if (op == Wipe) {
                    require(byte(locals[0], E::ByRef) && locals[1].kind == E::NativeUInt && width(locals[2]) == 16 &&
                            locals[3].kind == E::NativeUInt && width(locals[4]) == 64, "invalid clear block locals");
                    plan.block16 = locals[2].type_token;
                    plan.block64 = locals[4].type_token;
                } else if (op == ZeroPin) {
                    require(pinned(locals[0]), "invalid clear pin local");
                } else if (op == Copy) {
                    require(table_pointer(locals[0]) && locals[1].kind == E::NativeUInt &&
                            locals[2].kind == E::NativeUInt && byte(locals[3], E::ByRef) &&
                            byte(locals[4], E::ByRef), "unexpected array locals");
                } else if (op == Prefix) {
                    require(table_pointer(locals[0]) && locals[1].kind == E::NativeUInt &&
                            byte(locals[2], E::ByRef) && byte(locals[3], E::ByRef), "unexpected prefix locals");
                } else if (op == Move) {
                    require(byte(locals[0], E::ByRef) && byte(locals[1], E::ByRef) &&
                            locals[2].kind == E::NativeUInt && locals[3].kind == E::NativeUInt,
                            "unexpected span move locals");
                } else {
                    require(pinned(locals[0]) && byte(locals[1], E::Pointer) && pinned(locals[2]),
                            "unexpected pinning locals");
                }
            }
            fn.origin = &core.image;
            fn.owner = core.owners.at(method.token);
            fn.method = &method;
            decode(core, fn);
        }

        Op field(uint32_t token) {
            const auto row = token & mask;
            require(token >> 24 == 4 && row && row <= t.count(4), "expected array FieldDef");
            const auto owner = core.owners.at(token);
            const auto name = t.string(t.get(4, row, 1));
            const auto kind = reader.read_field(token).type.kind;
            const auto flags = t.get(4, row, 0);
            if (owner == plan.raw_type) {
                if (flags == 6 && kind == E::U4 && name == "Length") return ArrayLength;
                if (flags == 6 && kind == E::U1 && name == "Data") return Data;
            } else if (owner == plan.header_type) {
                if (flags == 6 && kind == E::U1 && name == "Data") return HeaderData;
            } else if (owner == plan.table_type) {
                if (flags == 6 && kind == E::U2 && name == "ComponentSize") return Component;
                if (flags == 1 && kind == E::U4 && name == "Flags") return Flags;
                if (flags == 6 && kind == E::U4 && name == "BaseSize") return BaseSize;
            }
            throw metadata::ParseError{5, 0, "unexpected array field"};
        }

        void qcall(const Method& method, bool zero = false) const {
            require(method.flags == 0x2091 && method.impl_flags == 0x80 && !method.rva && !method.il_size &&
                    method.parameter_count == (zero ? 2u : 3u), "unexpected buffer import");
            unsigned matches = 0;
            for (uint32_t row = 1; row <= t.count(28); ++row) {
                if (t.get(28, row, 1) != (((method.token & mask) << 1) | 1u)) continue;
                const auto module = t.get(28, row, 3);
                require(t.get(28, row, 0) == 0x101 &&
                        t.string(t.get(28, row, 2)) == (zero ? "Buffer_Clear" : "Buffer_MemMove") &&
                        module && module <= t.count(26) && t.string(t.get(26, module, 0)) == "QCall",
                        "invalid buffer QCall binding");
                ++matches;
            }
            require(matches == 1, "missing or duplicate buffer QCall");
        }

        uint8_t width(const metadata::TypeNode& arg) const {
            if (arg.kind == E::U1) return 1;
            if (arg.kind == E::I2) return 2;
            if (arg.kind == E::I4) return 4;
            if (arg.kind == E::I8) return 8;
            require(arg.kind == E::ValueType && (arg.type_token >> 24) == 2, "invalid move element");
            const auto row = arg.type_token & mask;
            const auto& cls = core.classes.at(arg.type_token);
            const auto name = t.string(t.get(2, row, 1));
            require(!cls.generic && !cls.initializer && cls.attributes == 0x10010b &&
                    Run::system_type(core, cls.enclosing, "SpanHelpers") &&
                    Run::system_type(core, cls.base, "ValueType") && t.string(t.get(2, row, 2)).empty() &&
                    (name == "Block16" || name == "Block64") &&
                    t.get(2, row, 4) == (row == t.count(2) ? t.count(4) + 1u : t.get(2, row + 1, 4)),
                    "invalid move block owner or layout");
            const uint8_t bytes = name == "Block16" ? 16 : 64;
            unsigned found = 0;
            for (uint32_t i = 1; i <= t.count(15); ++i) {
                if (t.get(15, i, 2) != row) continue;
                require(!t.get(15, i, 0) && t.get(15, i, 1) == bytes, "invalid move block size");
                ++found;
            }
            require(found == 1, "missing or ambiguous move block size");
            return bytes;
        }

        Edge resolve(uint32_t token, bool alignment) {
            if (token >> 24 == 4) return {field(token), nullptr};
            const bool generic = token >> 24 == 43;
            const auto spec = generic ? metadata::read_method_spec(core.pe, t, token, {0, alignment ? 1u : 0u}) :
                                        metadata::MethodSpec{};
            const auto& method = definition(core, generic ? spec.method_token : token);
            const auto owner = core.owners.at(method.token);
            const auto sig = reader.read(method.token);
            const auto& args = sig.signature.children;
            if (generic && spec.arguments.size() == 2 && sig.generic_arity == 2 &&
                method.name == "As" && named(owner, "Unsafe") && method.flags == 0x96 &&
                linked_static_body(method) && method.signature_size == 9 &&
                spec.arguments[0].kind == E::U1 &&
                (spec.arguments[1].kind == E::NativeInt || spec.arguments[1].kind == E::I4)) {
                constexpr uint8_t signature[] = {0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0};
                require(std::equal(std::begin(signature), std::end(signature),
                                   core.image.bytes.data() + method.signature_offset), "invalid pointer cast");
                metadata::validate_generic_method_constraints(core.pe, t, method.token, {}, spec.arguments);
                return {spec.arguments[1].kind == E::NativeInt ? AsNative : AsBounds, &method};
            }
            require(args.size() == method.parameter_count + 1u && sig.generic_arity == (generic ? 1u : 0u),
                    "unexpected array call arity");
            const auto matches = [&](std::initializer_list<uint8_t> bytes) {
                return method.signature_size == bytes.size() &&
                       std::equal(bytes.begin(), bytes.end(), core.image.bytes.data() + method.signature_offset);
            };
            const auto& name = method.name;
            if (generic) {
                require(spec.arguments.size() == 1 && linked_static_body(method) &&
                        named(owner, "Unsafe"), "unexpected array intrinsic");
                const auto& arg = spec.arguments.front();
                if (alignment) {
                    require(name == "AsPointer" && method.flags == 0x96 &&
                            matches({0x10, 1, 1, 0xf, 1, 0x10, 0x1e, 0}) &&
                            arg.kind == E::MethodVar && !arg.variable, "invalid alignment byref projection");
                    metadata::TypeNode byte;
                    byte.kind = E::U1;
                    metadata::validate_generic_method_constraints(core.pe, t, method.token, {}, {byte});
                    return {Pointer, &method};
                }
                metadata::validate_generic_method_constraints(core.pe, t, method.token, {}, spec.arguments);
                if (arg.kind == E::U1 && name == "OpportunisticMisalignment" && method.flags == 0x93 &&
                    matches({0x10, 1, 2, 0x19, 0x10, 0x1e, 0, 0x19})) return {Alignment, &method};
                require(method.flags == 0x96, "unexpected array intrinsic visibility");
                if (arg.kind == E::I4 && name == "Add" &&
                    matches({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8})) return {AddDimension, &method};
                if (arg.kind == E::NativeInt && name == "Add") {
                    if (matches({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18})) return {AddNative, &method};
                    if (matches({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8})) return {AddNativeInt, &method};
                }
                if (arg.kind == E::Class && name == "As" && matches({0x10, 1, 1, 0x1e, 0, 0x1c})) {
                    if (plan.bodies[ArrayData].method && named(arg.type_token, "RawData")) {
                        type(plan.header_type, arg.type_token, "RawData");
                        return {RawHeader, &method};
                    }
                    type(plan.raw_type, arg.type_token, "RawArrayData");
                    return {Raw, &method};
                }
                if (arg.kind == E::U1) {
                    if ((name == "AddByteOffset" || name == "Add") &&
                        matches({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}))
                        return {name == "Add" ? AddSize : Offset, &method};
                    if (name == "Add" && matches({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8}))
                        return {AddInt, &method};
                    if (name == "ByteOffset" && matches({0x10, 1, 2, 0x18, 0x10, 0x1e, 0, 0x10, 0x1e, 0}))
                        return {Distance, &method};
                    if (name == "AreSame" && matches({0x10, 1, 2, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0}))
                        return {Equal, &method};
                }
                if (name == "ReadUnaligned" && matches({0x10, 1, 1, 0x1e, 0, 0x10, 5}))
                    return {Read, &method, width(arg)};
                if (name == "WriteUnaligned" && matches({0x10, 1, 2, 1, 0x10, 5, 0x1e, 0}))
                    return {Write, &method, width(arg)};
            } else if (name == "GetMethodTable" && named(owner, "RuntimeHelpers") && method.flags == 0x93 &&
                       linked_static_body(method) && !sig.signature.calling_convention && args.size() == 2 &&
                       args[1].kind == E::Object && table_pointer(args[0])) {
                return {Table, &method};
            } else if (owner == plan.table_type) {
                if (name == "AreSameType" && method.flags == 0x93 && !sig.signature.calling_convention &&
                    args.size() == 3 && args[0].kind == E::Boolean && table_pointer(args[1]) && table_pointer(args[2]))
                    return {Same, &method};
                if (name == "get_MultiDimensionalArrayRank" && method.flags == 0x886 &&
                    matches({0x20, 0, 8})) return {MatrixRank, &method};
                if (method.flags == 0x886 && matches({0x20, 0, 2})) {
                    if (name == "get_IsSzArray") return {Vector, &method};
                    if (name == "get_ContainsGCPointers") return {Contains, &method};
                }
            } else if (Run::system_type(core, owner, "Array") && method.flags == 0x883 &&
                       name == "get_NativeLength" && matches({0x20, 0, 0x19})) {
                return {Length, &method};
            } else if (Run::system_type(core, owner, "ThrowHelper") && method.flags == 0x93 &&
                       name == "ThrowIndexOutOfRangeException" && !method.impl_flags && matches({0, 0, 1})) {
                return {ThrowIndex, &method};
            } else if (Run::system_type(core, owner, "IndexOutOfRangeException") && method.flags == 0x1886 &&
                       name == ".ctor" && method.il_size && !method.impl_flags && matches({0x20, 0, 1}) &&
                       exception_reason(method.type)) {
                return {IndexCtor, &method};
            } else if (Run::system_type(core, owner, "SpanHelpers") && name == "Memmove" &&
                       method.flags == 0x93 && matches({0, 3, 1, 0x10, 5, 0x10, 5, 0x19})) {
                return {Move, &method};
            } else if (method.type == "System.Runtime.InteropServices.MemoryMarshal" &&
                       name == "GetArrayDataReference" && method.flags == 0x96 && method.impl_flags == 0x100 &&
                       !core.classes.at(owner).generic && !core.classes.at(owner).enclosing &&
                       !core.classes.at(owner).initializer && !sig.signature.calling_convention && args.size() == 2 &&
                       args[0].kind == E::ByRef && args[0].children.size() == 1 && args[0].children[0].kind == E::U1 &&
                       args[1].kind == E::Class && Run::system_type(core, args[1].type_token, "Array")) {
                return {ArrayData, &method};
            } else if (Run::system_type(core, owner, "SpanHelpers") && name == "ClearWithoutReferences" &&
                       method.flags == 0x96 && matches({0, 2, 1, 0x10, 5, 0x19})) {
                return {Wipe, &method};
            } else if (Run::system_type(core, owner, "SpanHelpers") && name == "ClearWithReferences" &&
                       method.flags == 0x96 && !method.impl_flags && matches({0, 2, 1, 0x10, 0x18, 0x19})) {
                return {ClearRefs, &method};
            } else if (Run::system_type(core, owner, "Buffer") &&
                       matches({0, 3, 1, 0x10, 5, 0x10, 5, 0x19}) && name != "MemmoveInternal") {
                if (name == "BulkMoveWithWriteBarrier" && method.flags == 0x93 && !method.impl_flags)
                    return {Bulk, &method};
                if (name == "BulkMoveWithWriteBarrierBatch" && method.flags == 0x91 && method.impl_flags == 8)
                    return {Batch, &method};
                if (name == "BulkMoveWithWriteBarrierInternal" && method.flags == 0x91 &&
                    method.impl_flags == 0x1000 && !method.rva && !method.il_size) return {BulkInternal, &method};
            } else if (method.type == "System.Threading.Thread" && name == "FastPollGC" &&
                       method.flags == 0x93 && !method.impl_flags && !method.local_count && !method.has_sections &&
                       !core.classes.at(owner).generic && !core.classes.at(owner).enclosing && matches({0, 0, 1})) {
                // This CoreLib MethodDef is a recursive VM intrinsic, not an
                // ordinary managed wrapper. Only accept the self-call form.
                Function poll;
                poll.origin = &core.image;
                poll.owner = owner;
                poll.method = &method;
                decode(core, poll);
                require(poll.code.size() == 2 && poll.code[0].op == 0x28 &&
                        poll.code[0].operand == method.token && !poll.code[0].tail &&
                        !poll.code[0].constraint && poll.code[1].op == 0x2a, "invalid GC poll intrinsic");
                return {FastPoll, &method};
            } else if (Run::system_type(core, owner, "Buffer") && name == "ZeroMemoryInternal") {
                if (method.flags == 0x93 && matches({0, 2, 1, 0x10, 5, 0x19})) return {ZeroPin, &method};
                if (matches({0, 2, 1, 0x0f, 1, 0x19})) {
                    qcall(method, true);
                    return {ZeroImport, &method};
                }
            } else if (Run::system_type(core, owner, "Buffer") && name == "MemmoveInternal") {
                if (method.flags == 0x93 && matches({0, 3, 1, 0x10, 5, 0x10, 5, 0x19})) return {Pin, &method};
                if (matches({0, 3, 1, 0x0f, 5, 0x0f, 5, 0x19})) {
                    qcall(method);
                    return {QCall, &method};
                }
            }
            throw metadata::ParseError{5, 0, "unsupported array call"};
        }

        Edge edge(uint32_t token, bool alignment = false) {
            const auto found = plan.edges.find(token);
            if (found != plan.edges.end()) return found->second;
            const auto result = resolve(token, alignment);
            if (result.op < BodyCount) body(result.op, *result.method);
            plan.edges.emplace(token, result);
            return result;
        }
    };

    enum class Tag {
        Empty, Constant, Array, Type, Raw, FlagBits, Capacity, Width, Src, Dst, Count, End,
        SrcOffset, DstOffset, ByteCount, Start, From, To, PinFrom, PinTo, PtrFrom, PtrTo,
        Native, Payload, PointerBits, BlockSlot, ZeroBlock, Header, WordAddress, WordCount, Fault,
        Bounds, Dimensions, FirstLower, Rank, HeaderBytes
    };
    struct Word {
        Tag tag = Tag::Empty;
        uintptr_t bits = 0;
    };
    using Args = std::array<Word, 5>;

    // Reproject each checked endpoint after every managed call.
    struct Endpoint {
        uint32_t id = 0;
        std::vector<int32_t>* fresh = nullptr;
        const Storage* arrays = nullptr;
        // Optional disjoint byte regions for callers outside Array.Copy.
        const unsigned char* input = nullptr;
        unsigned char* output = nullptr;
        size_t extent = 0;
        const std::u16string_view* text = nullptr;
        std::u16string* writable = nullptr;
        // A value array has a dedicated invocation-local page. A checked
        // transfer cannot call user code or allocate new value records.
        std::vector<uint8_t>* page = nullptr;
        size_t stride = sizeof(int32_t);
        ValuePool* tracked = nullptr;
        Storage* objects = nullptr;
        Storage* i32_dest = nullptr;
        StringPool* string_arrays = nullptr;
        // For primitive matrices id denotes the descriptor in ArrayViews,
        // not a GC handle. It resolves the physical owner on each access.
        ArrayViews* numeric = nullptr;
        // The CLI header contains one length and one lower bound per
        // dimension. Only the first lower bound participates in linear APIs.
        uint32_t rank = 0;
        int32_t lower = 0;

        size_t base_size() const {
            return 3 * sizeof(uintptr_t) + rank * 2 * sizeof(int32_t);
        }

        size_t size(IntLists* lists) const {
            if (numeric) return static_cast<size_t>(numeric->matrix_length(*objects, id));
            if (string_arrays) return static_cast<size_t>(string_arrays->array_length(id));
            if (i32_dest) return static_cast<size_t>(i32_dest->length(id));
            if (objects) return static_cast<size_t>(objects->length(id));
            if (tracked) return static_cast<size_t>(tracked->array_length(id));
            if (text) return text->size();
            if (writable) return writable->size();
            if (page) return page->size() / stride;
            if (arrays) return static_cast<size_t>(arrays->length(id));
            return fresh ? fresh->size() * sizeof(int32_t) / stride : lists->items(id).size();
        }
        bool same(const Endpoint& other) const {
            return id == other.id && fresh == other.fresh && arrays == other.arrays &&
                   input == other.input && output == other.output &&
                   text == other.text && writable == other.writable && page == other.page &&
                   tracked == other.tracked && objects == other.objects &&
                   i32_dest == other.i32_dest && string_arrays == other.string_arrays && numeric == other.numeric;
        }
        unsigned char* address(IntLists* lists, uintptr_t at, uintptr_t length) const {
            if (numeric) {
                uint8_t* data = nullptr;
                require(objects && numeric->borrow_matrix_bytes(*objects, id, at, length, data),
                        "invalid numeric matrix extent");
                return data;
            }
            require(!arrays && !input && !text && !tracked && !objects, "invalid raw array projection");
            if (page) {
                require(at <= page->size() && length <= page->size() - at, "value array page extent");
                return at ? page->data() + at : page->data();
            }
            if (output) {
                require(at <= extent && length <= extent - at, "byte output extent");
                return output + at;
            }
            if (writable) {
                const size_t bytes = writable->size() * sizeof(char16_t);
                require(at <= bytes && length <= bytes - at, "text write extent");
                return reinterpret_cast<unsigned char*>(writable->data()) + at;
            }
            auto& data = fresh ? *fresh : lists->add_storage(id).data;
            const auto bytes = data.size() * sizeof(int32_t);
            require(at <= bytes && length <= bytes - at, "array access extent");
            return reinterpret_cast<unsigned char*>(data.data()) + at;
        }
        void read(IntLists* lists, uintptr_t at, unsigned char* dst, uintptr_t length) const {
            if (input) {
                require(at <= extent && length <= extent - at, "byte input extent");
                std::memcpy(dst, input + at, length);
                return;
            }
            if (text) {
                const size_t bytes = text->size() * sizeof(char16_t);
                require(at <= bytes && length <= bytes - at, "text read extent");
                std::memcpy(dst, reinterpret_cast<const unsigned char*>(text->data()) + at, length);
                return;
            }
            if (!arrays) {
                std::memcpy(dst, address(lists, at, length), length);
                return;
            }
            // Heap arrays have no persistent raw pointer. Project the exact
            // bytes requested by the intrinsic or QCall through Storage.
            const auto bytes = size(lists) * sizeof(int32_t);
            require(at <= bytes && length <= bytes - at, "collection array read extent");
            while (length) {
                const auto value = arrays->element(id, static_cast<int32_t>(at / sizeof(int32_t)));
                const auto skip = at % sizeof(int32_t);
                const auto width = std::min(length, sizeof(int32_t) - skip);
                std::memcpy(dst, reinterpret_cast<const unsigned char*>(&value) + skip, width);
                dst += width;
                at += width;
                length -= width;
            }
        }
        void write_bytes(IntLists* lists, uintptr_t at, const unsigned char* src, uintptr_t length) const {
            if (!i32_dest) {
                std::memcpy(address(lists, at, length), src, length);
                return;
            }
            const auto bytes = size(lists) * sizeof(int32_t);
            require(at <= bytes && length <= bytes - at, "collection array write extent");
            while (length) {
                const auto index = static_cast<int32_t>(at / sizeof(int32_t));
                const auto skip = at % sizeof(int32_t);
                const auto width = std::min(length, sizeof(int32_t) - skip);
                int32_t value = (skip || width < sizeof(int32_t)) ? i32_dest->element(id, index) : 0;
                std::memcpy(reinterpret_cast<unsigned char*>(&value) + skip, src, width);
                i32_dest->set_element(id, index, value);
                src += width;
                at += width;
                length -= width;
            }
        }
    };

    struct Execution {
        const ArrayMove& plan;
        Binder* binder;
        IntLists* lists;
        Endpoint source;
        Endpoint destination;
        interp::Result& result;
        const interp::Options& options;
        Trace* trace;
        size_t stores = 0;
        size_t events = 0;
        bool moved = false;
        uintptr_t first = 0, last = 0, length = 0;
        bool references = false;
        bool invalid_matrix = false;
        LinkedValueArray::MatrixError* matrix_error = nullptr;
        // Only a rejected matrix Clear has a constructor subgraph to enter.
        using IndexConstructor = std::function<void(const Function&, const Instruction&, uint32_t)>;
        const IndexConstructor* index_constructor = nullptr;

        void extent(Tag tag, uintptr_t at, uintptr_t bytes) const {
            if (binder) return;
            const auto base = tag == Tag::From ? first : last;
            require(at >= base && at - base <= length && bytes <= length - (at - base),
                    "out of bounds block operation");
        }

        void event(const Method& method, const Instruction& site, const Method& callee, const char* action) {
            ++events;
            // A reference clear makes Unsafe.Add calls per pointer slot.
            // Each charged instruction emits at most an entry and its exit,
            // plus the entry and exit of the root call itself.
            require(references ? (events + 1) / 2 <= result.steps + 1 : events <= 256, "too many array move calls");
            if (trace) trace->at(trace->used++) = {&method, &site, &callee, action};
        }

        Word fail(const Method& caller, const Instruction& ins, const char* reason) {
            result.status = 7;
            result.image = plan.bodies[Move].origin ? plan.bodies[Move].origin :
                           plan.bodies[Wipe].origin ? plan.bodies[Wipe].origin :
                           plan.bodies[Bulk].origin ? plan.bodies[Bulk].origin :
                           plan.bodies[Constrained].origin;
            result.method = &caller;
            result.il_offset = ins.il;
            result.reason = reason;
            return {};
        }

        Word call(const Method& caller, const Instruction& ins, Op op, uint32_t depth, const Args& args) {
            const auto& fn = plan.bodies[op];
            const auto& method = *fn.method;
            if (depth >= options.max_depth) return fail(caller, ins, "array move call depth");
            const ir::Instruction call_ins{ir::Op::Call, ins.il, 0, 0, method.parameter_count, op, ins.operand};
            if (options.on_safepoint) options.on_safepoint(options.user, caller, call_ins, depth);
            if (options.on_call) options.on_call(options.user, caller, call_ins, method);
            event(caller, ins, method, "enter");
            if (options.on_enter) options.on_enter(options.user, method, depth + 1);
            const auto value = run(op, depth + 1, args);
            if (!result.status) event(caller, ins, method, "return");
            return value;
        }

#include "vm/typed/linked_list_memmove.inc"
#include "vm/typed/linked_value_clear.inc"
#include "vm/typed/linked_value_barrier.inc"

        Word run(Op op, uint32_t depth, const Args& args) {
            if (op == Move || op == Alignment || op == Wipe) return span(op, depth, args);
            if (op == Bulk || op == Batch || op == ClearRefs) return transfer(op, depth, args);
            if (op == Clear || op == ClearRange || op == ArrayData || op == ZeroPin || op == ThrowIndex)
                return clear(op, depth, args);
            const auto& fn = plan.bodies[op];
            const auto& method = *fn.method;
            std::array<Word, stack_limit> stack{};
            Args locals{};
            size_t top = 0;
            const auto push = [&](Tag tag, uintptr_t bits = 0) {
                require(top < method.max_stack && tag != Tag::Empty, "array move stack overflow");
                stack[top++] = {tag, bits};
            };
            const auto pop_any = [&] {
                require(top, "empty array move stack");
                return stack[--top];
            };
            const auto pop = [&](Tag tag) {
                const auto value = pop_any();
                require(value.tag == tag, "array move stack mismatch");
                return value.bits;
            };
            const auto immediate = [&](Word word) {
                require(word.tag == Tag::Constant,
                        "unknown array move constant");
                return word.bits;
            };
            const auto next = [&](uint32_t token) {
                return binder ? binder->edge(token) : plan.edges.at(token);
            };
            size_t pc = 0;
            while (pc < fn.code.size()) {
                const auto& ins = fn.code[pc++];
                if (result.steps >= options.budget) return fail(method, ins, "array move instruction budget");
                ++result.steps;
                require(!ins.constraint && !ins.tail && !ins.alignment && !ins.read_only && !ins.is_volatile,
                        "unexpected array move prefix");
                const auto branch = [&](bool taken) {
                    require(!top && ins.target >= pc && ins.target < fn.code.size(), "array move branch");
                    if (taken) pc = ins.target;
                };
                switch (ins.op) {
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: {
                    require(ins.operand < args.size(), "array move argument");
                    const auto value = args[ins.operand];
                    push(value.tag, value.bits);
                    break;
                }
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: {
                    require(ins.operand < method.local_count, "array move local load");
                    const auto value = locals[ins.operand];
                    push(value.tag, value.bits);
                    break;
                }
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: {
                    const auto slot = ins.operand;
                    require(slot < method.local_count, "array move local store");
                    auto value = pop_any();
                    if (op == Copy) {
                        constexpr Tag kinds[] = {Tag::Type, Tag::Width, Tag::ByteCount, Tag::From, Tag::To};
                        require(value.tag == kinds[slot], "array copy local type");
                    } else if (op == Prefix) {
                        constexpr Tag kinds[] = {Tag::Type, Tag::ByteCount, Tag::From, Tag::To};
                        require(value.tag == kinds[slot], "array prefix local type");
                    } else if (slot == 1) {
                        require(op == Pin && value.tag == Tag::PtrFrom, "array source pointer");
                    } else {
                        require(op == Pin && (slot == 0 || slot == 2), "array move pinning");
                        if (value.tag == Tag::Constant) {
                            require(!value.bits && stores && locals[slot].tag == (slot ? Tag::PinFrom : Tag::PinTo),
                                    "invalid array unpin");
                            value = {};
                        } else {
                            require(value.tag == (slot ? Tag::From : Tag::To) && !stores, "array pin provenance");
                            value.tag = slot ? Tag::PinFrom : Tag::PinTo;
                        }
                    }
                    locals[slot] = value;
                    break;
                }
                case 0x16: case 0x19: case 0x1a: case 0x1e: case 0x1f: case 0x20:
                    push(Tag::Constant, ins.operand);
                    break;
                case 0x2c: case 0x39: {
                    const auto value = pop_any();
                    branch(value.tag != Tag::Array && !immediate(value));
                    break;
                }
                case 0x32: {
                    require(!pop(Tag::Constant), "array lower bound");
                    const auto index = pop_any();
                    require(index.tag == Tag::Src || index.tag == Tag::Dst || index.tag == Tag::Count,
                            "array signed index");
                    // The list proof admits only nonnegative offsets and counts.
                    branch(static_cast<int32_t>(index.bits) < 0);
                    break;
                }
                case 0x35: {
                    const auto capacity = pop(Tag::Capacity);
                    const auto end = pop(op == Prefix ? Tag::Count : Tag::End);
                    branch(!binder && end > capacity);
                    break;
                }
                case 0x58: {
                    const auto count = pop(Tag::Count);
                    const auto index = pop_any();
                    require(index.tag == Tag::Src || index.tag == Tag::Dst, "array copy index");
                    push(Tag::End, index.bits + count);
                    break;
                }
                case 0x59: case 0x5c: {
                    require(op == MatrixRank, "unexpected matrix header arithmetic");
                    const auto right = pop(Tag::Constant);
                    const auto left = pop(Tag::Constant);
                    if (ins.op == 0x59) {
                        require(left >= right, "invalid matrix base size");
                        push(Tag::Constant, left - right);
                    } else {
                        require(right && left % right == 0, "invalid matrix rank divisor");
                        push(Tag::Constant, left / right);
                    }
                    break;
                }
                case 0x5a: {
                    const auto right = pop_any();
                    const auto left = pop_any();
                    if (right.tag == Tag::Width) {
                        require(left.tag == Tag::Count || left.tag == Tag::Src || left.tag == Tag::Dst,
                                "array byte extent");
                        const auto kind = left.tag == Tag::Count ? Tag::ByteCount :
                                          left.tag == Tag::Src ? Tag::SrcOffset : Tag::DstOffset;
                        push(kind, left.bits * right.bits);
                    } else {
                        push(Tag::Constant, immediate(left) * immediate(right));
                    }
                    break;
                }
                case 0x5f: {
                    const auto bits = pop(Tag::Constant);
                    const auto word = pop_any();
                    if (word.tag == Tag::FlagBits) {
                        // Project only MethodTable.ContainsGCPointers. GC
                        // layout of the actual element was checked before entry.
                        require(bits == 0x01000000u, "unexpected GC flag mask");
                        push(Tag::Constant, word.bits & bits);
                    } else {
                        push(Tag::Constant, immediate(word) & bits);
                    }
                    break;
                }
                case 0xd3: case 0xe0: {
                    auto value = pop_any();
                    if (value.tag == Tag::PinFrom) value.tag = Tag::PtrFrom;
                    else if (value.tag == Tag::PinTo) value.tag = Tag::PtrTo;
                    else require(value.tag == Tag::Constant || value.tag == Tag::Width || value.tag == Tag::Src ||
                                 value.tag == Tag::Dst || value.tag == Tag::Count || value.tag == Tag::End ||
                                 value.tag == Tag::Capacity, "array pointer conversion");
                    push(value.tag, value.bits);
                    break;
                }
                case 0xfe01: case 0xfe03: {
                    const auto b = pop_any();
                    const auto a = pop_any();
                    require(a.tag == b.tag && (a.tag == Tag::Constant || a.tag == Tag::Type),
                            "array metadata comparison");
                    push(Tag::Constant, ins.op == 0xfe01 ? a.bits == b.bits : a.bits > b.bits);
                    break;
                }
                case 0x7b: case 0x7c: {
                    const auto field = next(ins.operand).op;
                    require((ins.op == 0x7c) == (field == Data), "unexpected array field address");
                    if (field == Data || field == ArrayLength) {
                        const auto owner = pop(Tag::Raw);
                        if (field == Data) {
                            if (op == Prefix) push(owner ? Tag::To : Tag::From);
                            else push(Tag::Start, owner);
                        } else push(Tag::Capacity, binder ? 0 : (owner ? destination : source).size(lists));
                    } else {
                        pop(Tag::Type);
                        if (field == Component) push(Tag::Width, source.stride);
                        else if (field == Flags) push(Tag::FlagBits, references ? 0x01000000u : 0u);
                        else {
                            require(field == BaseSize && sizeof(uintptr_t) == 8, "unsupported array header");
                            push(Tag::Constant, source.base_size());
                        }
                    }
                    break;
                }
                case 0x28: case 0x6f: {
                    const auto edge = next(ins.operand);
                    require(edge.method && (ins.op == 0x6f) == (edge.op == Length), "wrong array call opcode");
                    if (edge.op < BodyCount) {
                        Args arguments{};
                        if (edge.op == Same) {
                            require(op == Copy || op == Prefix, "array type comparison caller");
                            arguments[1] = {Tag::Type, pop(Tag::Type)};
                            arguments[0] = {Tag::Type, pop(Tag::Type)};
                        } else if (edge.op == Vector || edge.op == Contains) {
                            require(op == Copy || op == Prefix, "array layout caller");
                            arguments[0] = {Tag::Type, pop(Tag::Type)};
                        } else if (edge.op == Length) {
                            require(op == Copy || op == Prefix, "array length caller");
                            arguments[0] = {Tag::Array, pop(Tag::Array)};
                        } else {
                            require((op == Copy || op == Prefix) && edge.op == (references ? Bulk : Move) && !moved,
                                    "array move caller");
                            arguments[2] = {Tag::ByteCount, pop(Tag::ByteCount)};
                            arguments[1] = {Tag::From, pop(Tag::From)};
                            arguments[0] = {Tag::To, pop(Tag::To)};
                            require(binder || (arguments[0].bits == last && arguments[1].bits == first &&
                                    arguments[2].bits == length), "changed array move extent");
                            moved = true;
                        }
                        const auto value = call(method, ins, edge.op, depth, arguments);
                        if (result.status) return {};
                        if (value.tag != Tag::Empty) push(value.tag, value.bits);
                        break;
                    }
                    event(method, ins, *edge.method, "service");
                    switch (edge.op) {
                    case Table:
                        pop(Tag::Array);
                        push(Tag::Type);
                        break;
                    case Raw:
                        push(Tag::Raw, pop(Tag::Array));
                        break;
                    case Offset: {
                        const auto relative = pop_any();
                        require(relative.tag == Tag::SrcOffset || relative.tag == Tag::DstOffset,
                                "array element offset");
                        require(pop(Tag::Start) == (relative.tag == Tag::DstOffset), "wrong array owner");
                        push(relative.tag == Tag::SrcOffset ? Tag::From : Tag::To, relative.bits);
                        break;
                    }
                    case QCall: {
                        require(op == Pin && !stores && locals[0].tag == Tag::PinTo &&
                                locals[2].tag == Tag::PinFrom, "array move without pinned arguments");
                        const auto count = pop(Tag::ByteCount);
                        const auto src = pop(Tag::PtrFrom);
                        const auto dst = pop(Tag::PtrTo);
                        if (!binder && count) {
                            extent(Tag::From, src, count);
                            extent(Tag::To, dst, count);
                            if (destination.i32_dest) {
                                std::vector<unsigned char> buf(count);
                                source.read(lists, src, buf.data(), count);
                                destination.write_bytes(lists, dst, buf.data(), count);
                            } else {
                                auto* data = destination.address(lists, dst, count);
                                if (source.arrays || source.input || source.text)
                                    source.read(lists, src, data, count);
                                else std::memmove(data, source.address(lists, src, count), count);
                            }
                        }
                        ++stores;
                        break;
                    }
                    default: throw metadata::ParseError{5, 0, "unsupported array service"};
                    }
                    break;
                }
                case 0x2a: {
                    Word result_value;
                    if (op == Length) result_value = {Tag::Capacity, pop(Tag::Capacity)};
                    else if (op == MatrixRank) {
                        const auto rank = pop(Tag::Constant);
                        require(rank == source.rank, "array rank does not match its descriptor");
                        result_value = {Tag::Rank, rank};
                    } else if (op == Same || op == Vector || op == Contains)
                        result_value = {Tag::Constant, pop(Tag::Constant)};
                    else {
                        require(moved && (op != Pin || stores == 1), "incomplete array move");
                        if (op == Pin)
                            require(locals[0].tag == Tag::Empty && locals[2].tag == Tag::Empty, "missing unpin");
                    }
                    require(!top, "array return stack mismatch");
                    return result_value;
                }
                default: throw metadata::ParseError{5, 0, "unsupported array move instruction"};
                }
            }
            throw metadata::ParseError{5, 0, "missing array return"};
        }

        void start_bytes(const Method& caller, const Instruction& site, uint32_t depth,
                         size_t src, size_t dst, size_t count) {
            first = src;
            last = dst;
            length = count;
            moved = true;
            const Args args{{{Tag::To, dst}, {Tag::From, src}, {Tag::ByteCount, count}}};
            call(caller, site, Move, depth, args);
        }

        void start(const Method& caller, const Instruction& site, uint32_t src, uint32_t dst, uint32_t count,
                   uint32_t depth = 1, Op entry = Copy) {
            require(entry == Copy || (entry == Prefix && !src && !dst), "invalid array overload");
            if (!binder) {
                const auto n = source.size(lists);
                const auto m = destination.size(lists);
                require(src <= n && count <= n - src && dst <= m && count <= m - dst,
                        "unsupported list array copy bounds");
                require(source.stride && source.stride == destination.stride &&
                        n <= SIZE_MAX / source.stride && m <= SIZE_MAX / destination.stride,
                        "incompatible array move width");
                first = src * source.stride;
                last = dst * destination.stride;
                length = count * source.stride;
            }
            const Args full{{{Tag::Array}, {Tag::Src, src}, {Tag::Array, 1}, {Tag::Dst, dst}, {Tag::Count, count}}};
            const Args prefix{{{Tag::Array}, {Tag::Array, 1}, {Tag::Count, count}}};
            call(caller, site, entry, depth, entry == Copy ? full : prefix);
        }
    };

    void bind(const Module& core, const Method& caller, const Instruction& site, const Method& method, Op op,
              bool references = false) {
        Binder binder(*this, core);
        binder.body(op, method);
        const interp::Options options;
        interp::Result result;
        Execution run{*this, &binder, nullptr, {}, {}, result, options, nullptr};
        run.references = references;
        run.start(caller, site, 0, 0, 0, 1, op);
        require(!result.status, "invalid array move plan");
        if (references) {
            for (Op id : {op, Same, Vector, Length, Contains, Bulk, Batch})
                require(bodies[id].method, "missing reference array move body");
        } else {
            for (Op id : {op, Same, Vector, Length, Contains, Move, Pin, Alignment})
                require(bodies[id].method, "missing array move body");
        }
    }

    ArrayMove() = default;
    ArrayMove(const Module& core, const Method& caller, const Instruction& site, const Method& method) {
        bind(core, caller, site, method, Copy);
    }
};
