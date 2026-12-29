// Sealed CoreLib IL binder and interpreter for System.Collections.Generic.Queue<T>
// instantiated at Int32, String, and Object. Included in linked_list_item.cpp so it
// reuses ArrayMove (Memmove / BulkMoveWithWriteBarrier / ClearWithReferences),
// LinkedListItem::Run (ThrowHelper), and LinkedListItem::Search (Array.IndexOf<int>).

struct LinkedQueue::Graph {
    using ArrayMove = LinkedListItem::ArrayMove;
    enum BodyId : uint8_t {
        Root,
        Grow, SetCapacity, MoveNext, ThrowForEmpty,
        ObjectCtor, ArrayEmpty,
        MathMax, MathMin,
        ThrowIfNegative, ThrowNegative, Int32IsNegative,
        ThrowIfLessThan, ThrowLess, Int32CompareTo,
        ThrowIfNull, ThrowNull,
        SrEmptyQueue, SrMustBeNonNeg, SrMustBeGreaterOrEq,
        ArrayIndexOf, EqCompIndexOf, StrEqEquals, StrEquals2, StrEqualsObj, StrEqualsHelper, ObjEquals,
        BodyCount
    };

    enum class EdgeKind : uint8_t {
        None,
        Body,
        Field,
        ArrayCopy,
        ArrayClear,
        HasReferences,
        IsBitwiseEquatable,
        ArrayIndexOfInt,
        EqCompDefault,
        EqCompVirtualIndexOf,
        EqCompVirtualEquals,
        ObjectVirtualEquals,
        SrGetResourceString,
        SrFormat2,
        SrFormat3,
        CtorInvalidOp,
        CtorArgOutOfRange3,
        CtorArgNull1,
        ThrowHelperRange,
        ThrowHelperArg,
        EmptyArrayField,
        StrGetLength,
        StrGetRawData,
        SpanSequenceEqual,
    };

    enum class QueueField : uint8_t { Array, Head, Tail, Size, Version, Count };

    struct Edge {
        EdgeKind kind = EdgeKind::None;
        BodyId body = BodyCount;
        QueueField field = QueueField::Count;
        const Method* method = nullptr;
        uint32_t selector0 = 0;
        uint32_t selector1 = 0;
    };

    struct BoundBody {
        Function fn;
        std::vector<Edge> edges;
        std::map<uint32_t, std::u16string> literals;
        bool sealed = false;
    };

    uint8_t element = 8;
    bool has_references = false;
    uint32_t queue_owner = 0;
    uint32_t string_type = 0;
    uint32_t empty_array_owner = 0;
    uint32_t empty_array_cctor_bytes = 0;
    std::array<uint32_t, static_cast<size_t>(QueueField::Count)> fields{};
    std::array<BoundBody, BodyCount> bodies{};
    std::shared_ptr<ArrayMove> array_copy;
    std::shared_ptr<ArrayMove> array_clear;
    std::shared_ptr<LinkedListItem::Search> int_search;
    std::shared_ptr<LinkedListItem> copy_range_fault;
    std::shared_ptr<LinkedListItem> copy_arg_fault;
    std::map<std::u16string, std::u16string> resources;

    size_t bytes() const noexcept {
        size_t total = empty_array_cctor_bytes;
        for (const auto& b : bodies) {
            if (b.fn.method) total += b.fn.method->il_size;
        }
        if (array_copy) total += array_copy->bytes();
        if (array_clear) total += array_clear->bytes();
        if (int_search) total += int_search->bytes();
        if (copy_range_fault) total += copy_range_fault->bytes();
        if (copy_arg_fault) total += copy_arg_fault->bytes();
        return total;
    }

    struct Binder {
        Graph& g;
        const Module& core;
        const metadata::Tables& t;
        metadata::MethodSignatureReader reader;
        LinkedQueue::Entry entry;
        uint32_t row = 0;
        std::array<const Method*, 4> helpers{}; // Grow, SetCapacity, MoveNext, ThrowForEmpty

        Binder(Graph& graph, const Module& module, LinkedQueue::Entry root_entry)
            : g(graph), core(module), t(core.tables), reader(core.pe, t), entry(root_entry) {}

        bool matches_blob(metadata::FileRange blob, std::initializer_list<uint8_t> sig) const {
            return blob.size == sig.size() &&
                   std::equal(sig.begin(), sig.end(), core.image.bytes.data() + blob.offset);
        }

        bool same_blob(metadata::FileRange a, metadata::FileRange b) const {
            const auto* p = core.image.bytes.data();
            return a.size == b.size && std::equal(p + a.offset, p + a.offset + a.size, p + b.offset);
        }

        bool named(uint32_t type, std::string_view name, std::string_view ns) const {
            const auto r = type & mask;
            return type >> 24 == 2 && r && r <= t.count(2) &&
                   t.string(t.get(2, r, 1)) == name && t.string(t.get(2, r, 2)) == ns;
        }

        const Method& find_method(uint32_t owner, std::string_view name,
                                  std::initializer_list<uint8_t> sig) const {
            const auto r = owner & mask;
            const auto end = r == t.count(2) ? t.count(6) + 1 : t.get(2, r + 1, 5);
            const Method* found = nullptr;
            for (auto i = t.get(2, r, 5); i < end; ++i) {
                if (t.string(t.get(6, i, 3)) != name || !matches_blob(t.blob(t.get(6, i, 4)), sig)) continue;
                require(!found, "ambiguous queue helper method");
                found = &definition(core, 0x06000000u | i);
            }
            require(found && core.owners.at(found->token) == owner, "missing queue helper method");
            return *found;
        }

        uint32_t find_type(std::string_view name, std::string_view ns) const {
            uint32_t found = 0;
            for (uint32_t i = 1; i <= t.count(2); ++i) {
                if (!named(0x02000000u | i, name, ns)) continue;
                require(!found, "ambiguous CoreLib type");
                found = 0x02000000u | i;
            }
            require(found, "missing CoreLib type");
            return found;
        }

        uint32_t queue_member_rid(uint32_t token) const {
            const auto rid = token & mask;
            require(token >> 24 == 10 && rid && rid <= t.count(10), "expected Queue<T> MemberRef");
            const auto parent = t.get(10, rid, 0);
            require((parent & 7u) == 4, "expected Queue<T> TypeSpec parent");
            const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {1, 0});
            const auto& parts = spec.type.children;
            require(spec.type.kind == E::GenericInst && parts.size() == 2 && parts[0].kind == E::Class &&
                    parts[0].type_token == g.queue_owner && variable(parts[1]), "wrong Queue<T> generic parent");
            return rid;
        }

        bool is_type_var0(uint32_t token, metadata::GenericScope scope) const {
            if (token >> 24 != 27) return false;
            const auto spec = metadata::read_type_spec(core.pe, t, token, scope);
            return spec.type.kind == E::Var && !spec.type.variable;
        }

        bool is_method_var0(uint32_t token, metadata::GenericScope scope) const {
            if (token >> 24 != 27) return false;
            const auto spec = metadata::read_type_spec(core.pe, t, token, scope);
            return spec.type.kind == E::MethodVar && !spec.type.variable;
        }

        void load_queue_layout(const Method& root) {
            g.queue_owner = core.owners.at(root.token);
            row = g.queue_owner & mask;
            const auto& cls = core.classes.at(g.queue_owner);
            require(!cls.enclosing && cls.attributes == 0x102001 && cls.generic &&
                    reader.type_arity(g.queue_owner) == 1 &&
                    named(g.queue_owner, "Queue`1", "System.Collections.Generic") &&
                    LinkedListItem::Run::system_type(core, cls.base, "Object"),
                    "unsupported Queue<T> declaring type");
            metadata::TypeNode elem_node;
            elem_node.kind = static_cast<E>(g.element);
            metadata::validate_generic_constraints(core.pe, t, g.queue_owner, {elem_node});
            require(query_reference_layout(core, elem_node, g.has_references),
                    "unsupported Queue<T> element layout");

            constexpr std::array<std::string_view, 5> expected_fields{"_array", "_head", "_tail", "_size", "_version"};
            const auto field_end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
            size_t found_count = 0;
            for (auto i = t.get(2, row, 4); i < field_end; ++i) {
                const auto attr = t.get(4, i, 0);
                if (attr & 0x10u) continue; // static fields
                const auto name = t.string(t.get(4, i, 1));
                const auto token = 0x04000000u | i;
                const auto f = reader.read_field(token);
                require(found_count < expected_fields.size() && name == expected_fields[found_count] &&
                        attr == 0x0001u && core.owners.at(token) == g.queue_owner,
                        "Queue<T> instance field mismatch");
                if (found_count == 0) {
                    require(f.type.kind == E::SzArray && f.type.children.size() == 1 && variable(f.type.children[0]),
                            "Queue<T> _array field type mismatch");
                } else {
                    require(f.type.kind == E::I4, "Queue<T> int field type mismatch");
                }
                g.fields[found_count++] = token;
            }
            require(found_count == expected_fields.size(), "incomplete Queue<T> instance layout");

            const auto method_end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
            for (auto i = t.get(2, row, 5); i < method_end; ++i) {
                const auto name = t.string(t.get(6, i, 3));
                const auto blob = t.blob(t.get(6, i, 4));
                const auto& m = definition(core, 0x06000000u | i);
                if (name == "Grow" && matches_blob(blob, {0x20, 1, 1, 8})) {
                    require(!helpers[0] && m.flags == 0x0081, "invalid Queue.Grow");
                    helpers[0] = &m;
                } else if (name == "SetCapacity" && matches_blob(blob, {0x20, 1, 1, 8})) {
                    require(!helpers[1] && m.flags == 0x0081, "invalid Queue.SetCapacity");
                    helpers[1] = &m;
                } else if (name == "MoveNext" && matches_blob(blob, {0x20, 1, 1, 0x10, 8})) {
                    require(!helpers[2] && m.flags == 0x0081, "invalid Queue.MoveNext");
                    helpers[2] = &m;
                } else if (name == "ThrowForEmptyQueue" && matches_blob(blob, {0x20, 0, 1})) {
                    require(!helpers[3] && m.flags == 0x0081, "invalid Queue.ThrowForEmptyQueue");
                    helpers[3] = &m;
                }
            }
            for (const auto* h : helpers) require(h != nullptr, "missing Queue<T> helper");
        }

        void verify_empty_array_cctor(uint32_t owner_td) {
            const auto& cls = core.classes.at(owner_td);
            const auto r = owner_td & mask;
            require(cls.enclosing && LinkedListItem::Run::system_type(core, cls.enclosing, "Array") &&
                    t.string(t.get(2, r, 1)) == "EmptyArray`1" && t.string(t.get(2, r, 2)).empty() &&
                    reader.type_arity(owner_td) == 1, "invalid EmptyArray<T> owner");
            const auto& cctor = find_method(owner_td, ".cctor", {0, 0, 1});
            require(cctor.flags == 0x1891 && !cctor.impl_flags && !cctor.has_sections && !cctor.local_count &&
                    cctor.il_size && cctor.il_size <= 64, "invalid EmptyArray .cctor");
            Function fn;
            fn.origin = &core.image;
            fn.owner = owner_td;
            fn.method = &cctor;
            decode(core, fn);
            require(fn.code.size() == 4 && fn.code[0].op == 0x16 && fn.code[1].op == 0x8d &&
                    fn.code[2].op == 0x80 && fn.code[3].op == 0x2a &&
                    is_type_var0(fn.code[1].operand, {1, 0}), "unexpected EmptyArray .cctor IL");
            const auto rid = fn.code[2].operand & mask;
            require(fn.code[2].operand >> 24 == 10 && t.string(t.get(10, rid, 1)) == "Value",
                    "unexpected EmptyArray .cctor store");
            g.empty_array_owner = owner_td;
            g.empty_array_cctor_bytes = static_cast<uint32_t>(cctor.il_size);
        }

        void bind_body(BodyId id, const Method& method) {
            auto& slot = g.bodies[id];
            if (slot.fn.method) {
                require(slot.fn.method == &method, "ambiguous queue body binding");
                return;
            }
            const auto header = core.pe.method_body(method.rva, t.offset(6, method.token & mask, 0),
                                                    {t.count(1), t.count(2), t.count(27)});
            require(!method.has_sections && !header.has_sections && header.il.offset == method.il_offset &&
                    header.il.size == method.il_size && method.il_size && method.il_size <= 512 &&
                    header.local_signature == method.local_signature && header.max_stack == method.max_stack &&
                    method.max_stack <= stack_limit && !(method.impl_flags & ~0x0348u),
                    "unsupported queue method frame");
            slot.fn.origin = &core.image;
            slot.fn.owner = core.owners.at(method.token);
            slot.fn.method = &method;
            decode(core, slot.fn);
            slot.edges.resize(slot.fn.code.size());

            const auto scope = reader.method_scope(method.token);
            size_t skip_begin = slot.fn.code.size();
            size_t skip_end = slot.fn.code.size();
            for (size_t i = 0; i < slot.fn.code.size(); ++i) {
                if (i >= skip_begin && i < skip_end) continue;
                const auto& ins = slot.fn.code[i];
                auto& edge = slot.edges[i];
                require(!ins.tail && !ins.alignment && !ins.is_volatile && !ins.implementation,
                        "unsupported queue prefix");
                if (ins.op == 0x72) {
                    const auto text = metadata::UserStringHeap(core.pe).read(
                        ins.operand, method.il_offset + ins.il + 1, 1024);
                    slot.literals.emplace(ins.operand, text);
                } else if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d) {
                    const auto rid = queue_member_rid(ins.operand);
                    const auto fname = t.string(t.get(10, rid, 1));
                    bool matched = false;
                    for (size_t f = 0; f < g.fields.size(); ++f) {
                        const auto frow = g.fields[f] & mask;
                        if (fname != t.string(t.get(4, frow, 1))) continue;
                        require(same_blob(t.blob(t.get(10, rid, 2)), t.blob(t.get(4, frow, 2))),
                                "queue field signature mismatch");
                        edge.kind = EdgeKind::Field;
                        edge.field = static_cast<QueueField>(f);
                        matched = true;
                        break;
                    }
                    require(matched, "unknown Queue<T> field");
                } else if (ins.op == 0x7e) {
                    require(id == ArrayEmpty, "unexpected ldsfld in queue graph");
                    const auto rid = ins.operand & mask;
                    require(ins.operand >> 24 == 10 && rid && rid <= t.count(10) &&
                            t.string(t.get(10, rid, 1)) == "Value", "unexpected Array.Empty field");
                    const auto parent = t.get(10, rid, 0);
                    require((parent & 7u) == 4, "expected EmptyArray TypeSpec");
                    const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), scope);
                    require(spec.type.kind == E::GenericInst && spec.type.children.size() == 2 &&
                            spec.type.children[0].kind == E::Class &&
                            spec.type.children[1].kind == E::MethodVar && !spec.type.children[1].variable,
                            "invalid EmptyArray<!!0> TypeSpec");
                    verify_empty_array_cctor(spec.type.children[0].type_token);
                    edge.kind = EdgeKind::EmptyArrayField;
                } else if (ins.op == 0x75) {
                    require(id == StrEqualsObj &&
                            LinkedListItem::Run::system_type(core, ins.operand, "String"),
                            "unexpected isinst in queue graph");
                    g.string_type = ins.operand;
                } else if (ins.op == 0x8d || ins.op == 0xa3 || ins.op == 0xa4 || ins.op == 0x81 ||
                           ins.op == 0xfe15 || ins.op == 0x8f) {
                    if (ins.op == 0x8f) require(ins.read_only && id == EqCompIndexOf, "unexpected ldelema");
                    require(is_type_var0(ins.operand, scope), "unexpected type operand in queue graph");
                } else if (ins.op == 0x8c) {
                    require(is_type_var0(ins.operand, scope) || is_method_var0(ins.operand, scope),
                            "unexpected box operand in queue graph");
                } else if (ins.op == 0x73) {
                    const auto& ctor = definition(core, ins.operand);
                    const auto cowner = core.owners.at(ctor.token);
                    const auto csig = t.blob(t.get(6, ctor.token & mask, 4));
                    if (id == ThrowForEmpty && LinkedListItem::Run::system_type(core, cowner, "InvalidOperationException") &&
                        ctor.name == ".ctor" && ctor.flags == 0x1886 && matches_blob(csig, {0x20, 1, 1, 0x0e})) {
                        edge.kind = EdgeKind::CtorInvalidOp;
                        edge.method = &ctor;
                    } else if ((id == ThrowNegative || id == ThrowLess) &&
                               LinkedListItem::Run::system_type(core, cowner, "ArgumentOutOfRangeException") &&
                               ctor.name == ".ctor" && ctor.flags == 0x1886 &&
                               matches_blob(csig, {0x20, 3, 1, 0x0e, 0x1c, 0x0e})) {
                        edge.kind = EdgeKind::CtorArgOutOfRange3;
                        edge.method = &ctor;
                    } else if (id == ThrowNull && LinkedListItem::Run::system_type(core, cowner, "ArgumentNullException") &&
                               ctor.name == ".ctor" && ctor.flags == 0x1886 &&
                               matches_blob(csig, {0x20, 1, 1, 0x0e})) {
                        edge.kind = EdgeKind::CtorArgNull1;
                        edge.method = &ctor;
                    } else {
                        throw metadata::ParseError{5, 0, "unexpected newobj in queue graph"};
                    }
                } else if (ins.op == 0x28 || ins.op == 0x6f) {
                    bind_call(id, slot, i, scope);
                    if (id == ArrayIndexOf && edge.kind == EdgeKind::IsBitwiseEquatable) {
                        require(i + 1 < slot.fn.code.size() &&
                                (slot.fn.code[i + 1].op == 0x2c || slot.fn.code[i + 1].op == 0x39) &&
                                slot.fn.code[i + 1].target > i + 1 &&
                                slot.fn.code[i + 1].target < slot.fn.code.size(),
                                "invalid IsBitwiseEquatable branch in Array.IndexOf");
                        skip_begin = i + 2;
                        skip_end = slot.fn.code[i + 1].target;
                    }
                }
            }
            if (id == ArrayIndexOf) {
                require(skip_begin < skip_end, "missing IsBitwiseEquatable gate in Array.IndexOf");
            }
            if (id == ThrowForEmpty) {
                require(g.bodies[SrEmptyQueue].sealed, "missing SR.get_InvalidOperation_EmptyQueue in ThrowForEmptyQueue");
            }
            if (id == Root) {
                if (entry == Entry::Enqueue) {
                    require(g.bodies[Grow].sealed && g.bodies[MoveNext].sealed,
                            "incomplete Queue.Enqueue call graph");
                } else if (entry == Entry::Dequeue) {
                    require(g.bodies[MoveNext].sealed && g.bodies[ThrowForEmpty].sealed,
                            "incomplete Queue.Dequeue call graph");
                } else if (entry == Entry::TryDequeue) {
                    require(g.bodies[MoveNext].sealed, "incomplete Queue.TryDequeue call graph");
                } else if (entry == Entry::Peek) {
                    require(g.bodies[ThrowForEmpty].sealed, "incomplete Queue.Peek call graph");
                } else if (entry == Entry::Clear) {
                    require(g.array_clear != nullptr, "incomplete Queue.Clear call graph");
                } else if (entry == Entry::Trim || entry == Entry::TrimCap) {
                    require(g.bodies[SetCapacity].sealed, "incomplete Queue.TrimExcess call graph");
                } else if (entry == Entry::EnsureCapacity) {
                    require(g.bodies[Grow].sealed && g.bodies[ThrowIfNegative].sealed,
                            "incomplete Queue.EnsureCapacity call graph");
                }
            }
            slot.sealed = true;
        }

        void bind_call(BodyId id, BoundBody& slot, size_t index, metadata::GenericScope scope) {
            const auto& ins = slot.fn.code[index];
            auto& edge = slot.edges[index];
            const auto token = ins.operand;

            // Constrained calls in ThrowIfNegative<int>, ThrowIfLessThan<int>, ObjectEqualityComparer<T>.IndexOf
            if (ins.constraint) {
                if (id == ThrowIfNegative && ins.op == 0x28 && token >> 24 == 10 &&
                    is_method_var0(ins.constraint, scope)) {
                    const auto rid = token & mask;
                    require(t.string(t.get(10, rid, 1)) == "IsNegative", "expected INumberBase.IsNegative");
                    const auto i32 = find_type("Int32", "System");
                    const auto& target = find_method(i32, "IsNegative", {0, 1, 2, 8});
                    edge.kind = EdgeKind::Body;
                    edge.body = Int32IsNegative;
                    edge.method = &target;
                    bind_body(Int32IsNegative, target);
                    return;
                }
                if (id == ThrowIfLessThan && ins.op == 0x6f && token >> 24 == 10 &&
                    is_method_var0(ins.constraint, scope)) {
                    const auto rid = token & mask;
                    require(t.string(t.get(10, rid, 1)) == "CompareTo", "expected IComparable.CompareTo");
                    const auto i32 = find_type("Int32", "System");
                    const auto& target = find_method(i32, "CompareTo", {0x20, 1, 8, 8});
                    edge.kind = EdgeKind::Body;
                    edge.body = Int32CompareTo;
                    edge.method = &target;
                    bind_body(Int32CompareTo, target);
                    return;
                }
                if (id == EqCompIndexOf && g.element == 28 && ins.op == 0x6f && token >> 24 == 6 &&
                    is_type_var0(ins.constraint, scope)) {
                    const auto& obj_eq = definition(core, token);
                    require(LinkedListItem::Run::system_type(core, core.owners.at(obj_eq.token), "Object") &&
                            obj_eq.name == "Equals" && matches_blob(t.blob(t.get(6, obj_eq.token & mask, 4)), {0x20, 1, 2, 0x1c}),
                            "expected Object.Equals(object)");
                    edge.kind = EdgeKind::ObjectVirtualEquals;
                    edge.method = &obj_eq;
                    bind_body(ObjEquals, obj_eq);
                    const auto str_td = find_type("String", "System");
                    g.string_type = str_td;
                    const auto& str_eq_obj = find_method(str_td, "Equals", {0x20, 1, 2, 0x1c});
                    bind_body(StrEqualsObj, str_eq_obj);
                    return;
                }
                throw metadata::ParseError{5, 0, "unexpected constrained call in queue graph"};
            }

            // MemberRef calls (Queue<T> private helpers, EqualityComparer<T>.get_Default/IndexOf/Equals)
            if (token >> 24 == 10) {
                const auto rid = token & mask;
                const auto mname = t.string(t.get(10, rid, 1));
                const auto msig = t.blob(t.get(10, rid, 2));
                const auto parent = t.get(10, rid, 0);
                require((parent & 7u) == 4, "expected generic TypeSpec MemberRef");
                const auto pspec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), scope);
                require(pspec.type.kind == E::GenericInst && pspec.type.children.size() == 2 &&
                        pspec.type.children[0].kind == E::Class, "invalid generic MemberRef parent");
                const auto powner = pspec.type.children[0].type_token;

                if (powner == g.queue_owner && variable(pspec.type.children[1])) {
                    const std::array<BodyId, 4> ids{Grow, SetCapacity, MoveNext, ThrowForEmpty};
                    for (size_t k = 0; k < 4; ++k) {
                        if (mname != helpers[k]->name) continue;
                        const auto callee_id = ids[k];
                        const bool allowed =
                            (callee_id == Grow && id == Root && (entry == Entry::Enqueue || entry == Entry::EnsureCapacity)) ||
                            (callee_id == SetCapacity && (id == Grow || (id == Root && (entry == Entry::Trim || entry == Entry::TrimCap)))) ||
                            (callee_id == MoveNext && id == Root && (entry == Entry::Enqueue || entry == Entry::Dequeue || entry == Entry::TryDequeue)) ||
                            (callee_id == ThrowForEmpty && id == Root && (entry == Entry::Dequeue || entry == Entry::Peek));
                        require(allowed && same_blob(msig, {helpers[k]->signature_offset, helpers[k]->signature_size}),
                                "Queue<T> helper call mismatch");
                        edge.kind = EdgeKind::Body;
                        edge.body = callee_id;
                        edge.method = helpers[k];
                        bind_body(callee_id, *helpers[k]);
                        return;
                    }
                    throw metadata::ParseError{5, 0, "unknown Queue<T> helper call"};
                }
                if (named(powner, "EqualityComparer`1", "System.Collections.Generic")) {
                    if (id == ArrayIndexOf && mname == "get_Default" && ins.op == 0x28 &&
                        pspec.type.children[1].kind == E::MethodVar && !pspec.type.children[1].variable) {
                        const auto r = powner & mask;
                        const auto end = r == t.count(2) ? t.count(6) + 1 : t.get(2, r + 1, 5);
                        const Method* def_m = nullptr;
                        for (auto i = t.get(2, r, 5); i < end; ++i) {
                            if (t.string(t.get(6, i, 3)) == "get_Default") {
                                require(!def_m, "ambiguous EqualityComparer.get_Default");
                                def_m = &definition(core, 0x06000000u | i);
                            }
                        }
                        require(def_m && def_m->parameter_count == 0, "missing EqualityComparer.get_Default");
                        edge.kind = EdgeKind::EqCompDefault;
                        edge.method = def_m;
                        return;
                    }
                    if (id == ArrayIndexOf && mname == "IndexOf" && ins.op == 0x6f &&
                        pspec.type.children[1].kind == E::MethodVar && !pspec.type.children[1].variable &&
                        matches_blob(msig, {0x20, 4, 8, 0x1d, 0x13, 0, 0x13, 0, 8, 8})) {
                        const uint32_t impl_td = g.element == 14
                            ? powner
                            : find_type("ObjectEqualityComparer`1", "System.Collections.Generic");
                        const auto& impl = find_method(impl_td, "IndexOf", {0x20, 4, 8, 0x1d, 0x13, 0, 0x13, 0, 8, 8});
                        edge.kind = EdgeKind::EqCompVirtualIndexOf;
                        edge.body = EqCompIndexOf;
                        edge.method = &impl;
                        bind_body(EqCompIndexOf, impl);
                        return;
                    }
                    if (id == EqCompIndexOf && g.element == 14 && mname == "Equals" && ins.op == 0x6f &&
                        variable(pspec.type.children[1]) && matches_blob(msig, {0x20, 2, 2, 0x13, 0, 0x13, 0})) {
                        const auto sec_td = find_type("StringEqualityComparer", "System.Collections.Generic");
                        const auto& seq = find_method(sec_td, "Equals", {0x20, 2, 2, 0x0e, 0x0e});
                        edge.kind = EdgeKind::EqCompVirtualEquals;
                        edge.body = StrEqEquals;
                        edge.method = &seq;
                        bind_body(StrEqEquals, seq);
                        return;
                    }
                }
                throw metadata::ParseError{5, 0, "unexpected MemberRef call in queue graph"};
            }

            // MethodSpec calls (Array.Empty<T>, IsReferenceOrContainsReferences<T>, Array.IndexOf<T>,
            // ThrowIfNegative<int>, ThrowNegative<int>, ThrowIfLessThan<int>, ThrowLess<int>, IsBitwiseEquatable<T>)
            if (token >> 24 == 43) {
                const auto spec = metadata::read_method_spec(core.pe, t, token, scope);
                const auto& m = definition(core, spec.method_token);
                const auto mowner = core.owners.at(m.token);
                const auto msig = t.blob(t.get(6, m.token & mask, 4));
                require(spec.arguments.size() == 1, "unexpected queue MethodSpec arity");
                const auto& arg = spec.arguments[0];

                if (LinkedListItem::Run::system_type(core, mowner, "Array") && m.name == "Empty" &&
                    matches_blob(msig, {0x10, 1, 0, 0x1d, 0x1e, 0}) && variable(arg)) {
                    edge.kind = EdgeKind::Body;
                    edge.body = ArrayEmpty;
                    edge.method = &m;
                    bind_body(ArrayEmpty, m);
                    return;
                }
                if (named(mowner, "RuntimeHelpers", "System.Runtime.CompilerServices") &&
                    m.name == "IsReferenceOrContainsReferences" && matches_blob(msig, {0x10, 1, 0, 2}) &&
                    variable(arg)) {
                    edge.kind = EdgeKind::HasReferences;
                    edge.method = &m;
                    return;
                }
                if (named(mowner, "RuntimeHelpers", "System.Runtime.CompilerServices") &&
                    m.name == "IsBitwiseEquatable" && matches_blob(msig, {0x10, 1, 0, 2}) &&
                    arg.kind == E::MethodVar && !arg.variable) {
                    edge.kind = EdgeKind::IsBitwiseEquatable;
                    edge.method = &m;
                    return;
                }
                if (LinkedListItem::Run::system_type(core, mowner, "Array") && m.name == "IndexOf" &&
                    matches_blob(msig, {0x10, 1, 4, 8, 0x1d, 0x1e, 0, 0x1e, 0, 8, 8}) && variable(arg)) {
                    if (g.element == 8) {
                        if (!g.int_search) {
                            LinkedTarget closed{&core.image, &m, {{}, {8}}};
                            LinkedListItem dummy;
                            g.int_search = std::make_shared<LinkedListItem::Search>(core, dummy, closed);
                        }
                        edge.kind = EdgeKind::ArrayIndexOfInt;
                        edge.method = &m;
                    } else {
                        edge.kind = EdgeKind::Body;
                        edge.body = ArrayIndexOf;
                        edge.method = &m;
                        bind_body(ArrayIndexOf, m);
                    }
                    return;
                }
                if (LinkedListItem::Run::system_type(core, mowner, "ArgumentOutOfRangeException")) {
                    if (m.name == "ThrowIfNegative" && matches_blob(msig, {0x10, 1, 2, 1, 0x1e, 0, 0x0e}) &&
                        arg.kind == E::I4) {
                        edge.kind = EdgeKind::Body;
                        edge.body = ThrowIfNegative;
                        edge.method = &m;
                        bind_body(ThrowIfNegative, m);
                        return;
                    }
                    if (m.name == "ThrowNegative" && matches_blob(msig, {0x10, 1, 2, 1, 0x1e, 0, 0x0e}) &&
                        arg.kind == E::MethodVar && !arg.variable) {
                        edge.kind = EdgeKind::Body;
                        edge.body = ThrowNegative;
                        edge.method = &m;
                        bind_body(ThrowNegative, m);
                        return;
                    }
                    if (m.name == "ThrowIfLessThan" && matches_blob(msig, {0x10, 1, 3, 1, 0x1e, 0, 0x1e, 0, 0x0e}) &&
                        arg.kind == E::I4) {
                        edge.kind = EdgeKind::Body;
                        edge.body = ThrowIfLessThan;
                        edge.method = &m;
                        bind_body(ThrowIfLessThan, m);
                        return;
                    }
                    if (m.name == "ThrowLess" && matches_blob(msig, {0x10, 1, 3, 1, 0x1e, 0, 0x1e, 0, 0x0e}) &&
                        arg.kind == E::MethodVar && !arg.variable) {
                        edge.kind = EdgeKind::Body;
                        edge.body = ThrowLess;
                        edge.method = &m;
                        bind_body(ThrowLess, m);
                        return;
                    }
                }
                throw metadata::ParseError{5, 0, "unexpected MethodSpec call in queue graph"};
            }

            // Direct MethodDef calls
            const auto& m = definition(core, token);
            const auto mowner = core.owners.at(m.token);
            const auto msig = t.blob(t.get(6, m.token & mask, 4));
            if (LinkedListItem::Run::system_type(core, mowner, "Object") && m.name == ".ctor" &&
                matches_blob(msig, {0x20, 0, 1})) {
                require(id == Root && (entry == Entry::CtorEmpty || entry == Entry::CtorCap),
                        "unexpected Object..ctor call in queue graph");
                edge.kind = EdgeKind::Body;
                edge.body = ObjectCtor;
                edge.method = &m;
                bind_body(ObjectCtor, m);
                require(g.bodies[ObjectCtor].fn.code.size() == 1 && g.bodies[ObjectCtor].fn.code[0].op == 0x2a,
                        "invalid Object..ctor IL");
                return;
            }
            if (LinkedListItem::Run::system_type(core, mowner, "Math") && matches_blob(msig, {0, 2, 8, 8, 8})) {
                if (m.name == "Max") {
                    require(id == Grow, "unexpected Math.Max in queue graph");
                    edge.kind = EdgeKind::Body;
                    edge.body = MathMax;
                    edge.method = &m;
                    bind_body(MathMax, m);
                    return;
                }
                if (m.name == "Min") {
                    require(id == Root && entry == Entry::CopyTo, "unexpected Math.Min in queue graph");
                    edge.kind = EdgeKind::Body;
                    edge.body = MathMin;
                    edge.method = &m;
                    bind_body(MathMin, m);
                    return;
                }
            }
            if (LinkedListItem::Run::system_type(core, mowner, "Array") && m.name == "Copy" &&
                m.flags == 0x96 && m.parameter_count == 5) {
                require(id == SetCapacity || (id == Root && (entry == Entry::ToArray || entry == Entry::CopyTo)),
                        "unexpected Array.Copy in queue graph");
                if (!g.array_copy) {
                    auto mv = std::make_shared<ArrayMove>();
                    ArrayMove::Binder mb(*mv, core);
                    mb.body(ArrayMove::Copy, m);
                    const interp::Options opts;
                    interp::Result res;
                    ArrayMove::Execution run{*mv, &mb, nullptr, {}, {}, res, opts, nullptr};
                    run.references = g.has_references;
                    ArrayMove::Args cargs{};
                    cargs[0] = {ArrayMove::Tag::Array, 0};
                    cargs[1] = {ArrayMove::Tag::Src, 0};
                    cargs[2] = {ArrayMove::Tag::Array, 1};
                    cargs[3] = {ArrayMove::Tag::Dst, 0};
                    cargs[4] = {ArrayMove::Tag::Count, 0};
                    run.run(ArrayMove::Copy, 1, cargs);
                    require(!res.status, "invalid Queue Array.Copy plan");
                    if (g.has_references) {
                        require(mv->bodies[ArrayMove::Bulk].method && mv->bodies[ArrayMove::Batch].method,
                                "missing Queue barrier copy bodies");
                    } else {
                        for (auto op : {ArrayMove::Copy, ArrayMove::Same, ArrayMove::Vector, ArrayMove::Length,
                                        ArrayMove::Contains, ArrayMove::Move, ArrayMove::Pin, ArrayMove::Alignment})
                            require(mv->bodies[op].method, "missing Queue int copy bodies");
                    }
                    g.array_copy = std::move(mv);
                }
                edge.kind = EdgeKind::ArrayCopy;
                edge.method = &m;
                return;
            }
            if (LinkedListItem::Run::system_type(core, mowner, "Array") && m.name == "Clear" &&
                m.flags == 0x96 && m.parameter_count == 3) {
                require(id == Root && entry == Entry::Clear, "unexpected Array.Clear in queue graph");
                if (!g.array_clear) {
                    auto mv = std::make_shared<ArrayMove>();
                    ArrayMove::Binder mb(*mv, core);
                    mb.body(ArrayMove::ClearRange, m);
                    const interp::Options opts;
                    interp::Result res;
                    ArrayMove::Execution run{*mv, &mb, nullptr, {}, {}, res, opts, nullptr};
                    run.references = true;
                    ArrayMove::Args args{};
                    args[0] = {ArrayMove::Tag::Array, 0};
                    args[1] = {ArrayMove::Tag::Dst, 0};
                    args[2] = {ArrayMove::Tag::Count, 0};
                    run.run(ArrayMove::ClearRange, 1, args);
                    require(!res.status && mv->bodies[ArrayMove::ClearRefs].method,
                            "invalid Queue Array.Clear plan");
                    g.array_clear = std::move(mv);
                }
                edge.kind = EdgeKind::ArrayClear;
                edge.method = &m;
                return;
            }
            if (LinkedListItem::Run::system_type(core, mowner, "ArgumentNullException")) {
                if (m.name == "ThrowIfNull" && matches_blob(msig, {0, 2, 1, 0x1c, 0x0e})) {
                    edge.kind = EdgeKind::Body;
                    edge.body = ThrowIfNull;
                    edge.method = &m;
                    bind_body(ThrowIfNull, m);
                    return;
                }
                if (m.name == "Throw" && matches_blob(msig, {0, 1, 1, 0x0e})) {
                    edge.kind = EdgeKind::Body;
                    edge.body = ThrowNull;
                    edge.method = &m;
                    bind_body(ThrowNull, m);
                    return;
                }
            }
            if (LinkedListItem::Run::system_type(core, mowner, "SR")) {
                if (m.name == "get_InvalidOperation_EmptyQueue" && matches_blob(msig, {0, 0, 0x0e})) {
                    edge.kind = EdgeKind::Body;
                    edge.body = SrEmptyQueue;
                    edge.method = &m;
                    bind_body(SrEmptyQueue, m);
                    return;
                }
                if (m.name == "get_ArgumentOutOfRange_Generic_MustBeNonNegative" && matches_blob(msig, {0, 0, 0x0e})) {
                    edge.kind = EdgeKind::Body;
                    edge.body = SrMustBeNonNeg;
                    edge.method = &m;
                    bind_body(SrMustBeNonNeg, m);
                    return;
                }
                if (m.name == "get_ArgumentOutOfRange_Generic_MustBeGreaterOrEqual" && matches_blob(msig, {0, 0, 0x0e})) {
                    edge.kind = EdgeKind::Body;
                    edge.body = SrMustBeGreaterOrEq;
                    edge.method = &m;
                    bind_body(SrMustBeGreaterOrEq, m);
                    return;
                }
                if (m.name == "GetResourceString" && matches_blob(msig, {0, 1, 0x0e, 0x0e})) {
                    require(index >= 1 && slot.fn.code[index - 1].op == 0x72, "missing SR key literal");
                    const auto& key = slot.literals.at(slot.fn.code[index - 1].operand);
                    try {
                        g.resources.emplace(key, linked_resource(core, key));
                    } catch (const StorageError& e) {
                        throw metadata::ParseError{e.status, 0, e.reason};
                    }
                    edge.kind = EdgeKind::SrGetResourceString;
                    edge.method = &m;
                    return;
                }
                if (m.name == "Format" && matches_blob(msig, {0, 3, 0x0e, 0x0e, 0x1c, 0x1c})) {
                    edge.kind = EdgeKind::SrFormat2;
                    edge.method = &m;
                    return;
                }
                if (m.name == "Format" && matches_blob(msig, {0, 4, 0x0e, 0x0e, 0x1c, 0x1c, 0x1c})) {
                    edge.kind = EdgeKind::SrFormat3;
                    edge.method = &m;
                    return;
                }
            }
            if (LinkedListItem::Run::system_type(core, mowner, "ThrowHelper")) {
                const auto is_const = [](const Instruction& c) { return c.op >= 0x15 && c.op <= 0x20; };
                if (id == ArrayIndexOf) {
                    // Bounds helpers in Array.IndexOf<T> are unreachable for Queue<T>.Contains's valid slices,
                    // but still authenticate their MethodDef names.
                    require(m.name == "ThrowArgumentNullException" ||
                            m.name == "ThrowStartIndexArgumentOutOfRange_ArgumentOutOfRange_IndexMustBeLessOrEqual" ||
                            m.name == "ThrowCountArgumentOutOfRange_ArgumentOutOfRange_Count",
                            "unexpected Array.IndexOf ThrowHelper");
                    edge.kind = EdgeKind::None;
                    edge.method = &m;
                    return;
                }
                if (m.name == "ThrowArgumentOutOfRangeException" && m.parameter_count == 2) {
                    require(index >= 2 && is_const(slot.fn.code[index - 2]) && is_const(slot.fn.code[index - 1]),
                            "missing CopyTo range selectors");
                    edge.selector0 = slot.fn.code[index - 2].operand;
                    edge.selector1 = slot.fn.code[index - 1].operand;
                    if (!g.copy_range_fault) {
                        auto plan = std::shared_ptr<LinkedListItem>(new LinkedListItem());
                        plan->body_.origin = &core.image;
                        plan->body_.method = slot.fn.method;
                        plan->helper_ = &m;
                        const interp::Options opts;
                        interp::Result res;
                        using R = LinkedListItem::Run;
                        R{*plan, &core, plan.get(), res, opts, nullptr}.call(*slot.fn.method, ins,
                            LinkedListItem::Throw, 1, {R::Tag::Number, edge.selector0}, {R::Tag::Number, edge.selector1});
                        require(res.status == 6 && res.method == &m && !plan->parameter_.empty() &&
                                !plan->message_.empty(), "invalid CopyTo range ThrowHelper");
                        g.copy_range_fault = std::move(plan);
                    }
                    edge.kind = EdgeKind::ThrowHelperRange;
                    edge.method = &m;
                    return;
                }
                if (m.name == "ThrowArgumentException" && m.parameter_count == 1) {
                    require(index >= 1 && is_const(slot.fn.code[index - 1]), "missing CopyTo arg selector");
                    edge.selector0 = slot.fn.code[index - 1].operand;
                    if (!g.copy_arg_fault) {
                        auto plan = std::shared_ptr<LinkedListItem>(new LinkedListItem());
                        plan->body_.origin = &core.image;
                        plan->body_.method = slot.fn.method;
                        plan->helper_ = &m;
                        const interp::Options opts;
                        interp::Result res;
                        using R = LinkedListItem::Run;
                        R{*plan, &core, plan.get(), res, opts, nullptr}.call(*slot.fn.method, ins,
                            LinkedListItem::Throw, 1, {R::Tag::Number, edge.selector0}, {});
                        require(res.status == 6 && res.method == &m && !plan->message_.empty(),
                                "invalid CopyTo arg ThrowHelper");
                        g.copy_arg_fault = std::move(plan);
                    }
                    edge.kind = EdgeKind::ThrowHelperArg;
                    edge.method = &m;
                    return;
                }
            }
            if (LinkedListItem::Run::system_type(core, mowner, "String")) {
                if (m.name == "Equals" && matches_blob(msig, {0, 2, 2, 0x0e, 0x0e})) {
                    edge.kind = EdgeKind::Body;
                    edge.body = StrEquals2;
                    edge.method = &m;
                    bind_body(StrEquals2, m);
                    return;
                }
                if (m.name == "EqualsHelper" && matches_blob(msig, {0, 2, 2, 0x0e, 0x0e})) {
                    edge.kind = EdgeKind::Body;
                    edge.body = StrEqualsHelper;
                    edge.method = &m;
                    bind_body(StrEqualsHelper, m);
                    return;
                }
                if (m.name == "get_Length" && matches_blob(msig, {0x20, 0, 8})) {
                    edge.kind = EdgeKind::StrGetLength;
                    edge.method = &m;
                    return;
                }
                if (m.name == "GetRawStringDataAsUInt8" && matches_blob(msig, {0x20, 0, 0x10, 5})) {
                    edge.kind = EdgeKind::StrGetRawData;
                    edge.method = &m;
                    return;
                }
            }
            if (LinkedListItem::Run::system_type(core, mowner, "SpanHelpers") &&
                m.name == "SequenceEqual" && matches_blob(msig, {0, 3, 2, 0x10, 5, 0x10, 5, 0x19})) {
                edge.kind = EdgeKind::SpanSequenceEqual;
                edge.method = &m;
                return;
            }
            throw metadata::ParseError{5, 0, "unexpected MethodDef call in queue graph"};
        }
    };

    // Runtime value slot for the Queue<T> CoreLib IL interpreter.
    enum class ValTag : uint8_t {
        None, This, I32, I64, F64,
        Elem,           // QueueItem (bits + kind)
        QueueArray,     // Queue's own _array (kind: 0=live, 1=fresh_int_vec, 2=fresh_ref_obj, 3=caller_int_arr, 4=caller_str_arr, 5=caller_obj_arr, 6=empty)
        IntFieldRef,    // address of _head (0) or _tail (1)
        ArgIntRef,      // address of i32 argument (bits holds the i32 value)
        OutByRef,       // caller's out T parameter
        LocalElemRef,   // address of local slot (for initobj !0 in Dequeue/TryDequeue)
        LitString,      // pointer to std::u16string (from literals / resources / formatted)
        Comparer,       // EqualityComparer<T>.Default handle
        StrRawRef,      // string ID for GetRawStringDataAsUInt8
        ExceptionObj,   // constructed exception ready for throw
    };

    struct Val {
        ValTag tag = ValTag::None;
        uint64_t bits = 0;
        Kind kind = Kind::Null;
        const std::u16string* text = nullptr;
    };

    struct Execution {
        const Graph& g;
        QueueContext* ctx;
        IntLists::QueueIntStorage* int_q = nullptr;
        uint32_t int_tail = 0;
        QueueRefSlot* ref_q = nullptr;
        bool is_null_this = false;
        const interp::Options& options;
        Trace* trace = nullptr;
        uint64_t steps = 0;
        QueueItem out_value{};
        QueueException fault{};
        // Owned temporary buffers during a single Queue call
        std::vector<int32_t> fresh_int;
        std::deque<std::u16string> temp_strings;

        const std::u16string* make_string(std::u16string s) {
            temp_strings.push_back(std::move(s));
            return &temp_strings.back();
        }

        void emit(const Method& caller, const Instruction& site, const Method& callee, const char* ev) {
            if (trace) trace->at(trace->used++) = {&caller, &site, &callee, ev};
        }

        [[noreturn]] void fail_at(int32_t status, const Method& m, uint32_t il, const char* reason) {
            throw ir::Error{status, m.token, il, reason, g.bodies[Root].fn.origin};
        }

        int32_t array_length(const Val& arr, const Method& m, uint32_t il) {
            if (arr.tag != ValTag::QueueArray) fail_at(3, m, il, "expected array for ldlen");
            switch (arr.kind) {
            case Kind::Void: // Queue's own _array
                if (g.element == 8) return static_cast<int32_t>(int_q->data.size());
                return ref_q->array_ref ? ctx->storage->length(ref_q->array_ref) : 0;
            case Kind::I32: // fresh_int
                return static_cast<int32_t>(fresh_int.size());
            case Kind::Array: // caller / ToArray int[] in Storage
                return ctx->storage->length(static_cast<uint32_t>(arr.bits));
            case Kind::StringArray: // caller / ToArray string[] in StringPool
                return ctx->strings->array_length(static_cast<uint32_t>(arr.bits));
            case Kind::ObjectArray: // fresh or caller object[] in Storage
                return ctx->storage->length(static_cast<uint32_t>(arr.bits));
            case Kind::Null:
                fail_at(6, m, il, "System.NullReferenceException");
            default:
                fail_at(3, m, il, "invalid queue array descriptor");
            }
        }

        QueueItem array_load(const Val& arr, int32_t idx, const Method& m, uint32_t il) {
            if (arr.tag != ValTag::QueueArray) fail_at(3, m, il, "expected array for ldelem");
            if (arr.kind == Kind::Null) fail_at(6, m, il, "System.NullReferenceException");
            if (g.element == 8) {
                const auto& vec = arr.kind == Kind::I32 ? fresh_int : int_q->data;
                if (idx < 0 || static_cast<size_t>(idx) >= vec.size())
                    fail_at(6, m, il, "System.IndexOutOfRangeException");
                return {static_cast<uint32_t>(vec[static_cast<size_t>(idx)]), Kind::I32};
            }
            const uint32_t id = arr.kind == Kind::Void ? ref_q->array_ref : static_cast<uint32_t>(arr.bits);
            if (!id) fail_at(6, m, il, "System.NullReferenceException");
            const auto e = ctx->storage->object_element(id, idx);
            return {e.bits, e.kind};
        }

        void array_store(const Val& arr, int32_t idx, QueueItem val, const Method& m, uint32_t il) {
            if (arr.tag != ValTag::QueueArray) fail_at(3, m, il, "expected array for stelem");
            if (arr.kind == Kind::Null) fail_at(6, m, il, "System.NullReferenceException");
            if (g.element == 8) {
                auto& vec = arr.kind == Kind::I32 ? fresh_int : int_q->data;
                if (idx < 0 || static_cast<size_t>(idx) >= vec.size())
                    fail_at(6, m, il, "System.IndexOutOfRangeException");
                vec[static_cast<size_t>(idx)] = static_cast<int32_t>(val.bits);
                return;
            }
            const uint32_t id = arr.kind == Kind::Void ? ref_q->array_ref : static_cast<uint32_t>(arr.bits);
            if (!id) fail_at(6, m, il, "System.NullReferenceException");
            const Storage::ObjectElement elem{val.bits, val.bits ? val.kind : Kind::Null};
            ctx->storage->set_object_element(id, idx, elem);
        }

        ArrayMove::Endpoint make_endpoint(const Val& arr, bool is_dest, const Method& m, uint32_t il) {
            ArrayMove::Endpoint ep{};
            if (g.element == 8) {
                ep.stride = sizeof(int32_t);
                if (arr.kind == Kind::Void) {
                    ep.fresh = &int_q->data;
                } else if (arr.kind == Kind::I32) {
                    ep.fresh = &fresh_int;
                } else if (arr.kind == Kind::Array) {
                    ep.id = static_cast<uint32_t>(arr.bits);
                    if (is_dest) ep.i32_dest = ctx->storage;
                    else ep.arrays = ctx->storage;
                } else {
                    fail_at(3, m, il, "invalid int array copy endpoint");
                }
                return ep;
            }
            ep.stride = sizeof(gc::RefSlot);
            if (arr.kind == Kind::Void) {
                ep.id = ref_q->array_ref;
                ep.objects = ctx->storage;
            } else if (arr.kind == Kind::ObjectArray) {
                ep.id = static_cast<uint32_t>(arr.bits);
                ep.objects = ctx->storage;
            } else if (arr.kind == Kind::StringArray) {
                ep.id = static_cast<uint32_t>(arr.bits);
                ep.string_arrays = ctx->strings;
            } else {
                fail_at(3, m, il, "invalid reference array copy endpoint");
            }
            return ep;
        }

        uint32_t ensure_empty_objects() {
            if (!*ctx->empty_objects) *ctx->empty_objects = ctx->storage->object_array(0);
            return *ctx->empty_objects;
        }

        uint32_t ensure_empty_strings() {
            if (!*ctx->empty_strings) *ctx->empty_strings = ctx->strings->new_array(0);
            return *ctx->empty_strings;
        }

        Val run_body(BodyId id, const std::array<Val, 6>& args_in, uint32_t depth, bool for_to_array = false) {
            const auto& bound = g.bodies[id];
            const auto& fn = bound.fn;
            const auto& method = *fn.method;
            if (depth > options.max_depth) fail_at(7, method, 0, "queue call depth");
            if (options.on_enter) options.on_enter(options.user, method, depth);

            std::array<Val, 6> args = args_in;
            std::array<Val, stack_limit> stack{};
            std::array<Val, 4> locals{};
            size_t top = 0;

            const auto push = [&](Val v, uint32_t il) {
                if (top >= method.max_stack) fail_at(3, method, il, "queue stack overflow");
                stack[top++] = v;
            };
            const auto pop = [&](uint32_t il) -> Val {
                if (!top) fail_at(3, method, il, "queue stack underflow");
                return stack[--top];
            };
            const auto check_this = [&](const Val& v, uint32_t il) {
                if (v.tag != ValTag::This) fail_at(3, method, il, "expected queue receiver");
                if (is_null_this) fail_at(6, method, il, "System.NullReferenceException");
            };
            const auto as_i32 = [&](const Val& v, uint32_t il) -> int32_t {
                if (v.tag == ValTag::I32) return static_cast<int32_t>(static_cast<uint32_t>(v.bits));
                if (v.tag == ValTag::Elem && g.element == 8) return static_cast<int32_t>(static_cast<uint32_t>(v.bits));
                fail_at(3, method, il, "expected i32 operand");
            };
            const auto truth = [&](const Val& v, uint32_t il) -> bool {
                if (v.tag == ValTag::I32) return v.bits != 0;
                if (v.tag == ValTag::Elem) return v.bits != 0;
                if (v.tag == ValTag::QueueArray) return v.kind != Kind::Null;
                if (v.tag == ValTag::LitString) return v.text != nullptr;
                fail_at(3, method, il, "invalid branch operand");
            };

            size_t pc = 0;
            while (pc < fn.code.size()) {
                const auto& ins = fn.code[pc++];
                if (steps >= options.budget) fail_at(7, method, ins.il, "queue instruction budget");
                ++steps;
                const auto op = ins.op;
                const auto operand = ins.operand;

                switch (op) {
                case 0x00: break;
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                    push(args.at(operand), ins.il);
                    break;
                case 0x0f: // ldarga.s
                    if (id == ThrowIfLessThan && operand == 0) {
                        push({ValTag::ArgIntRef, static_cast<uint32_t>(as_i32(args[0], ins.il))}, ins.il);
                    } else {
                        fail_at(3, method, ins.il, "unexpected ldarga");
                    }
                    break;
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                    push(locals.at(operand), ins.il);
                    break;
                case 0x12: // ldloca.s
                    push({ValTag::LocalElemRef, operand}, ins.il);
                    break;
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                    locals.at(operand) = pop(ins.il);
                    break;
                case 0x14:
                    push({ValTag::Elem, 0, Kind::Null}, ins.il);
                    break;
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
                case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                case 0x1f: case 0x20:
                    push({ValTag::I32, static_cast<uint32_t>(operand)}, ins.il);
                    break;
                case 0x23:
                    push({ValTag::F64, ins.wide}, ins.il);
                    break;
                case 0x25:
                    if (!top) fail_at(3, method, ins.il, "dup underflow");
                    push(stack[top - 1], ins.il);
                    break;
                case 0x26:
                    (void)pop(ins.il);
                    break;
                case 0x2b: case 0x38:
                    pc = ins.target;
                    break;
                case 0x2c: case 0x39:
                    if (!truth(pop(ins.il), ins.il)) pc = ins.target;
                    break;
                case 0x2d: case 0x3a:
                    if (truth(pop(ins.il), ins.il)) pc = ins.target;
                    break;
                case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33:
                case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f: case 0x40: {
                    const auto rhs = pop(ins.il);
                    const auto lhs = pop(ins.il);
                    bool take = false;
                    if (lhs.tag == ValTag::I64 && rhs.tag == ValTag::I64) {
                        const auto a = static_cast<int64_t>(lhs.bits);
                        const auto b = static_cast<int64_t>(rhs.bits);
                        if (op == 0x2e || op == 0x3b) take = a == b;
                        else if (op == 0x2f || op == 0x3c) take = a >= b;
                        else if (op == 0x30 || op == 0x3d) take = a > b;
                        else if (op == 0x31 || op == 0x3e) take = a <= b;
                        else if (op == 0x32 || op == 0x3f) take = a < b;
                        else take = a != b;
                    } else if (lhs.tag == ValTag::Elem && rhs.tag == ValTag::Elem && g.element != 8) {
                        const bool eq = lhs.bits == rhs.bits && lhs.kind == rhs.kind;
                        if (op == 0x2e || op == 0x3b) take = eq;
                        else if (op == 0x33 || op == 0x40) take = !eq;
                        else fail_at(3, method, ins.il, "ordered comparison on ref");
                    } else {
                        const auto a = as_i32(lhs, ins.il);
                        const auto b = as_i32(rhs, ins.il);
                        if (op == 0x2e || op == 0x3b) take = a == b;
                        else if (op == 0x2f || op == 0x3c) take = a >= b;
                        else if (op == 0x30 || op == 0x3d) take = a > b;
                        else if (op == 0x31 || op == 0x3e) take = a <= b;
                        else if (op == 0x32 || op == 0x3f) take = a < b;
                        else take = a != b;
                    }
                    if (take) pc = ins.target;
                    break;
                }
                case 0x36: case 0x43: { // ble.un
                    const auto b = static_cast<uint32_t>(as_i32(pop(ins.il), ins.il));
                    const auto a = static_cast<uint32_t>(as_i32(pop(ins.il), ins.il));
                    if (a <= b) pc = ins.target;
                    break;
                }
                case 0x4a: { // ldind.i4
                    const auto addr = pop(ins.il);
                    if (addr.tag == ValTag::ArgIntRef) {
                        push({ValTag::I32, addr.bits}, ins.il);
                    } else if (addr.tag == ValTag::IntFieldRef && addr.bits <= 1) {
                        const uint32_t v = g.element == 8
                            ? (addr.bits == 0 ? int_q->head : int_tail)
                            : (addr.bits == 0 ? ref_q->head : ref_q->tail);
                        push({ValTag::I32, v}, ins.il);
                    } else {
                        fail_at(3, method, ins.il, "invalid ldind.i4");
                    }
                    break;
                }
                case 0x54: { // stind.i4
                    const auto val = static_cast<uint32_t>(as_i32(pop(ins.il), ins.il));
                    const auto addr = pop(ins.il);
                    if (addr.tag != ValTag::IntFieldRef || addr.bits > 1)
                        fail_at(3, method, ins.il, "invalid stind.i4");
                    if (g.element == 8) {
                        if (addr.bits == 0) int_q->head = val;
                        else int_tail = val;
                    } else {
                        if (addr.bits == 0) ref_q->head = val;
                        else ref_q->tail = val;
                    }
                    break;
                }
                case 0x58: { // add
                    const auto b = static_cast<uint32_t>(as_i32(pop(ins.il), ins.il));
                    const auto a = static_cast<uint32_t>(as_i32(pop(ins.il), ins.il));
                    push({ValTag::I32, static_cast<uint32_t>(a + b)}, ins.il);
                    break;
                }
                case 0x59: { // sub
                    const auto b = static_cast<uint32_t>(as_i32(pop(ins.il), ins.il));
                    const auto a = static_cast<uint32_t>(as_i32(pop(ins.il), ins.il));
                    push({ValTag::I32, static_cast<uint32_t>(a - b)}, ins.il);
                    break;
                }
                case 0x5a: { // mul
                    const auto rhs = pop(ins.il);
                    const auto lhs = pop(ins.il);
                    if (lhs.tag == ValTag::F64 && rhs.tag == ValTag::F64) {
                        double a = 0, b = 0;
                        std::memcpy(&a, &lhs.bits, sizeof(a));
                        std::memcpy(&b, &rhs.bits, sizeof(b));
                        const double prod = a * b;
                        uint64_t out = 0;
                        std::memcpy(&out, &prod, sizeof(out));
                        push({ValTag::F64, out}, ins.il);
                    } else {
                        const auto a = static_cast<uint32_t>(as_i32(lhs, ins.il));
                        const auto b = static_cast<uint32_t>(as_i32(rhs, ins.il));
                        push({ValTag::I32, static_cast<uint32_t>(a * b)}, ins.il);
                    }
                    break;
                }
                case 0x69: { // conv.i4
                    const auto v = pop(ins.il);
                    if (v.tag == ValTag::F64) {
                        double d = 0;
                        std::memcpy(&d, &v.bits, sizeof(d));
                        const auto i = static_cast<int32_t>(d);
                        push({ValTag::I32, static_cast<uint32_t>(i)}, ins.il);
                    } else {
                        push({ValTag::I32, static_cast<uint32_t>(as_i32(v, ins.il))}, ins.il);
                    }
                    break;
                }
                case 0x6a: { // conv.i8
                    const auto a = static_cast<int64_t>(as_i32(pop(ins.il), ins.il));
                    push({ValTag::I64, static_cast<uint64_t>(a)}, ins.il);
                    break;
                }
                case 0x6c: { // conv.r8
                    const double d = static_cast<double>(as_i32(pop(ins.il), ins.il));
                    uint64_t bits = 0;
                    std::memcpy(&bits, &d, sizeof(bits));
                    push({ValTag::F64, bits}, ins.il);
                    break;
                }
                case 0x6e: { // conv.u8 (zero-extend 32-bit int to uint64)
                    const auto u = static_cast<uint64_t>(static_cast<uint32_t>(as_i32(pop(ins.il), ins.il)));
                    push({ValTag::I64, u}, ins.il);
                    break;
                }
                case 0xe0: { // conv.u
                    const auto u = static_cast<uint64_t>(static_cast<uint32_t>(as_i32(pop(ins.il), ins.il)));
                    push({ValTag::I64, u}, ins.il);
                    break;
                }
                case 0x72: { // ldstr
                    push({ValTag::LitString, 0, Kind::String, &bound.literals.at(operand)}, ins.il);
                    break;
                }
                case 0x75: { // isinst System.String
                    const auto v = pop(ins.il);
                    if (v.tag == ValTag::Elem && v.kind == Kind::String && v.bits) {
                        push(v, ins.il);
                    } else {
                        push({ValTag::Elem, 0, Kind::Null}, ins.il);
                    }
                    break;
                }
                case 0x7b: { // ldfld
                    check_this(pop(ins.il), ins.il);
                    const auto f = bound.edges[pc - 1].field;
                    if (f == QueueField::Array) {
                        push({ValTag::QueueArray, 0, Kind::Void}, ins.il);
                    } else if (g.element == 8) {
                        const uint32_t v = f == QueueField::Head ? int_q->head :
                                           f == QueueField::Tail ? int_tail :
                                           f == QueueField::Size ? int_q->count : int_q->version;
                        push({ValTag::I32, v}, ins.il);
                    } else {
                        const uint32_t v = f == QueueField::Head ? ref_q->head :
                                           f == QueueField::Tail ? ref_q->tail :
                                           f == QueueField::Size ? ref_q->count : ref_q->version;
                        push({ValTag::I32, v}, ins.il);
                    }
                    break;
                }
                case 0x7c: { // ldflda
                    check_this(pop(ins.il), ins.il);
                    const auto f = bound.edges[pc - 1].field;
                    if (f != QueueField::Head && f != QueueField::Tail)
                        fail_at(3, method, ins.il, "unexpected Queue ldflda");
                    push({ValTag::IntFieldRef, f == QueueField::Head ? 0u : 1u}, ins.il);
                    break;
                }
                case 0x7d: { // stfld
                    const auto val = pop(ins.il);
                    check_this(pop(ins.il), ins.il);
                    const auto f = bound.edges[pc - 1].field;
                    if (f == QueueField::Array) {
                        if (val.tag != ValTag::QueueArray) fail_at(3, method, ins.il, "expected array for _array store");
                        if (g.element == 8) {
                            if (val.kind == Kind::I32) {
                                const auto new_cap = static_cast<uint32_t>(fresh_int.size());
                                int_q->data.swap(fresh_int);
                                fresh_int.clear();
                                int_q->allocated = int_q->allocated - int_q->capacity + new_cap;
                                int_q->capacity = new_cap;
                            } else if (val.kind == Kind::Array && !val.bits) {
                                // Empty array from Array.Empty<int>()
                                int_q->allocated = int_q->allocated - int_q->capacity;
                                int_q->data.clear();
                                int_q->capacity = 0;
                            } else {
                                fail_at(3, method, ins.il, "unexpected int _array store");
                            }
                        } else {
                            ref_q->array_ref = static_cast<uint32_t>(val.bits);
                        }
                    } else {
                        const auto n = static_cast<uint32_t>(as_i32(val, ins.il));
                        if (g.element == 8) {
                            if (f == QueueField::Head) int_q->head = n;
                            else if (f == QueueField::Tail) int_tail = n;
                            else if (f == QueueField::Size) int_q->count = n;
                            else int_q->version = n;
                        } else {
                            if (f == QueueField::Head) ref_q->head = n;
                            else if (f == QueueField::Tail) ref_q->tail = n;
                            else if (f == QueueField::Size) ref_q->count = n;
                            else ref_q->version = n;
                        }
                    }
                    break;
                }
                case 0x7e: { // ldsfld EmptyArray<T>.Value
                    if (g.element == 8) {
                        if (for_to_array) push({ValTag::QueueArray, ctx->storage->empty_array(), Kind::Array}, ins.il);
                        else push({ValTag::QueueArray, 0, Kind::Array}, ins.il);
                    } else if (g.element == 14 && for_to_array) {
                        push({ValTag::QueueArray, ensure_empty_strings(), Kind::StringArray}, ins.il);
                    } else {
                        push({ValTag::QueueArray, ensure_empty_objects(), Kind::ObjectArray}, ins.il);
                    }
                    break;
                }
                case 0x81: { // stobj !0 (TryDequeue / TryPeek writing to out T)
                    const auto val = pop(ins.il);
                    const auto dest = pop(ins.il);
                    if (dest.tag != ValTag::OutByRef) fail_at(3, method, ins.il, "unexpected stobj destination");
                    if (g.element == 8) out_value = {static_cast<uint32_t>(as_i32(val, ins.il)), Kind::I32};
                    else out_value = {static_cast<uint32_t>(val.bits), val.bits ? val.kind : Kind::Null};
                    break;
                }
                case 0x8c: { // box
                    // For ThrowNegative/ThrowLess (boxing I32) or ObjectEqualityComparer (no-op on object)
                    break;
                }
                case 0x8d: { // newarr !0
                    const auto count_signed = as_i32(pop(ins.il), ins.il);
                    if (count_signed < 0) fail_at(6, method, ins.il, "System.OverflowException");
                    const auto count = static_cast<uint32_t>(count_signed);
                    if (g.element == 8) {
                        if (for_to_array) {
                            const auto id_arr = ctx->storage->array(count_signed);
                            push({ValTag::QueueArray, id_arr, Kind::Array}, ins.il);
                        } else {
                            if (count > int_q->item_limit - int_q->allocated + int_q->capacity)
                                fail_at(7, method, ins.il, "list storage limit");
                            try {
                                fresh_int.assign(count, 0);
                            } catch (const std::bad_alloc&) {
                                fail_at(7, method, ins.il, "queue allocation failed");
                            }
                            push({ValTag::QueueArray, 0, Kind::I32}, ins.il);
                        }
                    } else if (g.element == 14 && for_to_array) {
                        const auto id_arr = ctx->strings->new_array(count_signed);
                        push({ValTag::QueueArray, id_arr, Kind::StringArray}, ins.il);
                    } else {
                        const auto id_arr = ctx->storage->object_array(count_signed);
                        push({ValTag::QueueArray, id_arr, Kind::ObjectArray}, ins.il);
                    }
                    break;
                }
                case 0x8e: { // ldlen
                    const auto len = array_length(pop(ins.il), method, ins.il);
                    push({ValTag::I32, static_cast<uint32_t>(len)}, ins.il);
                    break;
                }
                case 0x8f: { // readonly. ldelema !0 (in ObjectEqualityComparer<T>.IndexOf)
                    const auto idx = as_i32(pop(ins.il), ins.il);
                    const auto arr = pop(ins.il);
                    const auto item = array_load(arr, idx, method, ins.il);
                    push({ValTag::Elem, item.bits, item.kind}, ins.il);
                    break;
                }
                case 0xa3: { // ldelem !0
                    const auto idx = as_i32(pop(ins.il), ins.il);
                    const auto arr = pop(ins.il);
                    const auto item = array_load(arr, idx, method, ins.il);
                    push({ValTag::Elem, item.bits, item.kind}, ins.il);
                    break;
                }
                case 0xa4: { // stelem !0
                    const auto val = pop(ins.il);
                    const auto idx = as_i32(pop(ins.il), ins.il);
                    const auto arr = pop(ins.il);
                    const QueueItem item = g.element == 8
                        ? QueueItem{static_cast<uint32_t>(as_i32(val, ins.il)), Kind::I32}
                        : QueueItem{static_cast<uint32_t>(val.bits), val.bits ? val.kind : Kind::Null};
                    array_store(arr, idx, item, method, ins.il);
                    break;
                }
                case 0xfe15: { // initobj !0
                    const auto addr = pop(ins.il);
                    if (addr.tag == ValTag::LocalElemRef) {
                        locals.at(static_cast<size_t>(addr.bits)) = g.element == 8
                            ? Val{ValTag::Elem, 0, Kind::I32}
                            : Val{ValTag::Elem, 0, Kind::Null};
                    } else if (addr.tag == ValTag::OutByRef) {
                        out_value = g.element == 8 ? QueueItem{0, Kind::I32} : QueueItem{0, Kind::Null};
                    } else {
                        fail_at(3, method, ins.il, "unexpected initobj destination");
                    }
                    break;
                }
                case 0xfe01: { // ceq
                    const auto rhs = pop(ins.il);
                    const auto lhs = pop(ins.il);
                    bool eq = false;
                    if (lhs.tag == ValTag::Elem && rhs.tag == ValTag::Elem && g.element != 8) {
                        eq = lhs.bits == rhs.bits && lhs.kind == rhs.kind;
                    } else {
                        eq = as_i32(lhs, ins.il) == as_i32(rhs, ins.il);
                    }
                    push({ValTag::I32, eq ? 1u : 0u}, ins.il);
                    break;
                }
                case 0xfe04: { // clt
                    const auto rhs = as_i32(pop(ins.il), ins.il);
                    const auto lhs = as_i32(pop(ins.il), ins.il);
                    push({ValTag::I32, lhs < rhs ? 1u : 0u}, ins.il);
                    break;
                }
                case 0x73: { // newobj exception
                    const auto& edge = bound.edges[pc - 1];
                    emit(method, ins, *edge.method, "service");
                    if (edge.kind == EdgeKind::CtorInvalidOp) {
                        const auto msg = pop(ins.il);
                        fault = {};
                        fault.has_message = true;
                        fault.message = *msg.text;
                        push({ValTag::ExceptionObj, 0, Kind::Exception, nullptr}, ins.il);
                    } else if (edge.kind == EdgeKind::CtorArgOutOfRange3) {
                        const auto msg = pop(ins.il);
                        const auto actual = pop(ins.il);
                        const auto param = pop(ins.il);
                        fault = {};
                        fault.has_message = true;
                        fault.has_parameter = true;
                        fault.has_actual = true;
                        fault.message = *msg.text;
                        fault.parameter = *param.text;
                        fault.actual_i32 = as_i32(actual, ins.il);
                        push({ValTag::ExceptionObj, 1, Kind::Exception, nullptr}, ins.il);
                    } else if (edge.kind == EdgeKind::CtorArgNull1) {
                        const auto param = pop(ins.il);
                        fault = {};
                        fault.has_parameter = true;
                        fault.parameter = *param.text;
                        push({ValTag::ExceptionObj, 2, Kind::Exception, nullptr}, ins.il);
                    } else {
                        fail_at(3, method, ins.il, "unexpected newobj");
                    }
                    break;
                }
                case 0x7a: { // throw
                    const auto ex = pop(ins.il);
                    if (ex.tag != ValTag::ExceptionObj) fail_at(3, method, ins.il, "invalid throw operand");
                    const char* reason = ex.bits == 0 ? "System.InvalidOperationException" :
                                         ex.bits == 1 ? "System.ArgumentOutOfRangeException" :
                                         "System.ArgumentNullException";
                    emit(method, ins, method, "throw");
                    fail_at(6, method, ins.il, reason);
                }
                case 0x28: case 0x6f: {
                    const auto& edge = bound.edges[pc - 1];
                    switch (edge.kind) {
                    case EdgeKind::Body: {
                        const auto& callee = *edge.method;
                        const auto arity = callee.parameter_count + (g.bodies[edge.body].fn.method->flags & 0x10u ? 0u : 1u);
                        std::array<Val, 6> cargs{};
                        for (size_t k = arity; k-- > 0;) cargs[k] = pop(ins.il);
                        if (depth >= options.max_depth) fail_at(7, method, ins.il, "queue call depth");
                        const ir::Instruction call_ins{ir::Op::Call, ins.il, 0, 0, callee.parameter_count, edge.body, ins.operand};
                        if (options.on_safepoint) options.on_safepoint(options.user, method, call_ins, depth);
                        if (options.on_call) options.on_call(options.user, method, call_ins, callee);
                        emit(method, ins, callee, "enter");
                        Val ret{};
                        try {
                            ret = run_body(edge.body, cargs, depth + 1,
                                           edge.body == ArrayEmpty && for_to_array);
                        } catch (const ir::Error& err) {
                            if (err.status == 6) emit(method, ins, callee, "unwind");
                            throw;
                        }
                        emit(method, ins, callee, "return");
                        if (ret.tag != ValTag::None) push(ret, ins.il);
                        break;
                    }
                    case EdgeKind::HasReferences:
                        emit(method, ins, *edge.method, "service");
                        push({ValTag::I32, g.has_references ? 1u : 0u}, ins.il);
                        break;
                    case EdgeKind::IsBitwiseEquatable:
                        emit(method, ins, *edge.method, "service");
                        push({ValTag::I32, 0u}, ins.il);
                        break;
                    case EdgeKind::ArrayCopy: {
                        const auto count = as_i32(pop(ins.il), ins.il);
                        const auto dst_idx = as_i32(pop(ins.il), ins.il);
                        const auto dst_arr = pop(ins.il);
                        const auto src_idx = as_i32(pop(ins.il), ins.il);
                        const auto src_arr = pop(ins.il);
                        if (count < 0 || src_idx < 0 || dst_idx < 0)
                            fail_at(3, method, ins.il, "negative Queue Array.Copy range");
                        const auto src_ep = make_endpoint(src_arr, false, method, ins.il);
                        const auto dst_ep = make_endpoint(dst_arr, true, method, ins.il);
                        interp::Result outcome;
                        outcome.steps = steps;
                        ArrayMove::Execution runner{*g.array_copy, nullptr, nullptr, src_ep, dst_ep,
                                                    outcome, options, trace};
                        runner.references = g.has_references;
                        runner.start(method, ins, static_cast<uint32_t>(src_idx),
                                     static_cast<uint32_t>(dst_idx), static_cast<uint32_t>(count),
                                     depth, ArrayMove::Copy);
                        steps = outcome.steps;
                        if (outcome.status) {
                            throw ir::Error{outcome.status, outcome.method->token, outcome.il_offset,
                                            outcome.reason, outcome.image};
                        }
                        break;
                    }
                    case EdgeKind::ArrayClear: {
                        const auto count = as_i32(pop(ins.il), ins.il);
                        const auto idx = as_i32(pop(ins.il), ins.il);
                        const auto arr = pop(ins.il);
                        if (count < 0 || idx < 0) fail_at(3, method, ins.il, "negative Queue Array.Clear range");
                        const auto ep = make_endpoint(arr, true, method, ins.il);
                        interp::Result outcome;
                        outcome.steps = steps;
                        ArrayMove::Execution runner{*g.array_clear, nullptr, nullptr, ep, ep,
                                                    outcome, options, trace};
                        runner.references = true;
                        runner.last = static_cast<uintptr_t>(idx) * sizeof(gc::RefSlot);
                        runner.length = static_cast<uintptr_t>(count) * sizeof(gc::RefSlot);
                        ArrayMove::Args cargs{};
                        cargs[0] = {ArrayMove::Tag::Array, 0};
                        cargs[1] = {ArrayMove::Tag::Dst, static_cast<uintptr_t>(idx)};
                        cargs[2] = {ArrayMove::Tag::Count, static_cast<uintptr_t>(count)};
                        runner.call(method, ins, ArrayMove::ClearRange, depth, cargs);
                        steps = outcome.steps;
                        if (outcome.status) {
                            throw ir::Error{outcome.status, outcome.method->token, outcome.il_offset,
                                            outcome.reason, outcome.image};
                        }
                        break;
                    }
                    case EdgeKind::ArrayIndexOfInt: {
                        const auto count = as_i32(pop(ins.il), ins.il);
                        const auto start = as_i32(pop(ins.il), ins.il);
                        const auto needle = as_i32(pop(ins.il), ins.il);
                        const auto arr = pop(ins.il);
                        if (arr.tag != ValTag::QueueArray || arr.kind != Kind::Void)
                            fail_at(3, method, ins.il, "invalid int search array");
                        emit(method, ins, *edge.method, "enter");
                        LinkedListItem::Search::Execution runner{*g.int_search, nullptr, options, {}, trace};
                        runner.result.steps = steps;
                        runner.array = true;
                        runner.vector_i32 = &int_q->data;
                        runner.extent = static_cast<uint32_t>(int_q->data.size());
                        auto sargs = g.int_search->parameters(LinkedListItem::Search::ArraySlice);
                        sargs[0].value = 1u;
                        sargs[1].value = static_cast<uint32_t>(needle);
                        sargs[2].value = static_cast<uint32_t>(start);
                        sargs[3].value = static_cast<uint32_t>(count);
                        const auto found = runner.run(LinkedListItem::Search::ArraySlice, sargs, depth + 1);
                        steps = runner.result.steps;
                        if (runner.result.status) {
                            if (runner.result.status == 6) emit(method, ins, *edge.method, "unwind");
                            throw ir::Error{runner.result.status, runner.result.method->token,
                                            runner.result.il_offset, runner.result.reason, runner.result.image};
                        }
                        emit(method, ins, *edge.method, "return");
                        push({ValTag::I32, static_cast<uint32_t>(LinkedListItem::Search::Execution::number(found))}, ins.il);
                        break;
                    }
                    case EdgeKind::EqCompDefault:
                        emit(method, ins, *edge.method, "service");
                        push({ValTag::Comparer, 1u}, ins.il);
                        break;
                    case EdgeKind::EqCompVirtualIndexOf: {
                        const auto count = pop(ins.il);
                        const auto start = pop(ins.il);
                        const auto val = pop(ins.il);
                        const auto arr = pop(ins.il);
                        const auto comp = pop(ins.il);
                        std::array<Val, 6> cargs{comp, arr, val, start, count};
                        const auto& callee = *edge.method;
                        emit(method, ins, callee, "enter");
                        const auto res = run_body(edge.body, cargs, depth + 1);
                        emit(method, ins, callee, "return");
                        push(res, ins.il);
                        break;
                    }
                    case EdgeKind::EqCompVirtualEquals: {
                        const auto y = pop(ins.il);
                        const auto x = pop(ins.il);
                        const auto comp = pop(ins.il);
                        std::array<Val, 6> cargs{comp, x, y};
                        const auto& callee = *edge.method;
                        emit(method, ins, callee, "enter");
                        const auto res = run_body(edge.body, cargs, depth + 1);
                        emit(method, ins, callee, "return");
                        push(res, ins.il);
                        break;
                    }
                    case EdgeKind::ObjectVirtualEquals: {
                        const auto other = pop(ins.il);
                        const auto recv = pop(ins.il);
                        if (recv.kind == Kind::String && recv.bits) {
                            const auto& callee = *g.bodies[StrEqualsObj].fn.method;
                            emit(method, ins, callee, "enter");
                            const auto res = run_body(StrEqualsObj, {recv, other}, depth + 1);
                            emit(method, ins, callee, "return");
                            push(res, ins.il);
                        } else {
                            if (recv.kind == Kind::Object && recv.bits) {
                                const auto type_id = ctx->storage->type(static_cast<uint32_t>(recv.bits));
                                if (type_id && ctx->overrides_equals && ctx->overrides_equals(type_id))
                                    fail_at(5, method, ins.il, "unsupported overridden Equals in Queue<object>.Contains");
                            }
                            const auto& callee = *g.bodies[ObjEquals].fn.method;
                            emit(method, ins, callee, "enter");
                            const auto res = run_body(ObjEquals, {recv, other}, depth + 1);
                            emit(method, ins, callee, "return");
                            push(res, ins.il);
                        }
                        break;
                    }
                    case EdgeKind::SrGetResourceString: {
                        const auto key = pop(ins.il);
                        emit(method, ins, *edge.method, "service");
                        push({ValTag::LitString, 0, Kind::String, &g.resources.at(*key.text)}, ins.il);
                        break;
                    }
                    case EdgeKind::SrFormat2: {
                        const auto arg1 = pop(ins.il);
                        const auto arg0 = pop(ins.il);
                        const auto pat = pop(ins.il);
                        emit(method, ins, *edge.method, "service");
                        auto formatted = linked_format(*pat.text, *arg0.text,
                                                       static_cast<uint8_t>(E::I4),
                                                       static_cast<uint32_t>(as_i32(arg1, ins.il)), nullptr);
                        push({ValTag::LitString, 0, Kind::String, make_string(std::move(formatted))}, ins.il);
                        break;
                    }
                    case EdgeKind::SrFormat3: {
                        const auto arg2 = pop(ins.il);
                        const auto arg1 = pop(ins.il);
                        const auto arg0 = pop(ins.il);
                        const auto pat = pop(ins.il);
                        emit(method, ins, *edge.method, "service");
                        auto formatted = linked_format(*pat.text,
                                                       static_cast<uint8_t>(E::I4),
                                                       static_cast<uint32_t>(as_i32(arg1, ins.il)),
                                                       static_cast<uint8_t>(E::I4),
                                                       static_cast<uint32_t>(as_i32(arg2, ins.il)),
                                                       nullptr, arg0.text);
                        push({ValTag::LitString, 0, Kind::String, make_string(std::move(formatted))}, ins.il);
                        break;
                    }
                    case EdgeKind::ThrowHelperRange: {
                        const auto res_sel = static_cast<uint32_t>(as_i32(pop(ins.il), ins.il));
                        const auto arg_sel = static_cast<uint32_t>(as_i32(pop(ins.il), ins.il));
                        interp::Result outcome;
                        outcome.steps = steps;
                        using R = LinkedListItem::Run;
                        R{*g.copy_range_fault, nullptr, nullptr, outcome, options, trace}.call(
                            method, ins, LinkedListItem::Throw, depth,
                            {R::Tag::Number, arg_sel}, {R::Tag::Number, res_sel});
                        steps = outcome.steps;
                        fault = {};
                        fault.has_message = true;
                        fault.has_parameter = true;
                        fault.message = g.copy_range_fault->message();
                        fault.parameter = g.copy_range_fault->parameter();
                        throw ir::Error{outcome.status, outcome.method->token, outcome.il_offset,
                                        outcome.reason, outcome.image};
                    }
                    case EdgeKind::ThrowHelperArg: {
                        const auto res_sel = static_cast<uint32_t>(as_i32(pop(ins.il), ins.il));
                        interp::Result outcome;
                        outcome.steps = steps;
                        using R = LinkedListItem::Run;
                        R{*g.copy_arg_fault, nullptr, nullptr, outcome, options, trace}.call(
                            method, ins, LinkedListItem::Throw, depth,
                            {R::Tag::Number, res_sel}, {});
                        steps = outcome.steps;
                        fault = {};
                        fault.has_message = true;
                        fault.message = g.copy_arg_fault->message();
                        throw ir::Error{outcome.status, outcome.method->token, outcome.il_offset,
                                        outcome.reason, outcome.image};
                    }
                    case EdgeKind::StrGetLength: {
                        const auto s = pop(ins.il);
                        if (s.tag != ValTag::Elem || s.kind != Kind::String || !s.bits)
                            fail_at(6, method, ins.il, "System.NullReferenceException");
                        emit(method, ins, *edge.method, "service");
                        const auto len = static_cast<int32_t>(ctx->strings->text(static_cast<uint32_t>(s.bits)).size());
                        push({ValTag::I32, static_cast<uint32_t>(len)}, ins.il);
                        break;
                    }
                    case EdgeKind::StrGetRawData: {
                        const auto s = pop(ins.il);
                        if (s.tag != ValTag::Elem || s.kind != Kind::String || !s.bits)
                            fail_at(6, method, ins.il, "System.NullReferenceException");
                        emit(method, ins, *edge.method, "service");
                        push({ValTag::StrRawRef, s.bits, Kind::String}, ins.il);
                        break;
                    }
                    case EdgeKind::SpanSequenceEqual: {
                        const auto byte_len = pop(ins.il).bits;
                        const auto b_ref = pop(ins.il);
                        const auto a_ref = pop(ins.il);
                        if (a_ref.tag != ValTag::StrRawRef || b_ref.tag != ValTag::StrRawRef)
                            fail_at(3, method, ins.il, "invalid SequenceEqual operands");
                        emit(method, ins, *edge.method, "service");
                        const auto& a = ctx->strings->text(static_cast<uint32_t>(a_ref.bits));
                        const auto& b = ctx->strings->text(static_cast<uint32_t>(b_ref.bits));
                        const bool ok = byte_len == a.size() * sizeof(char16_t) &&
                                        byte_len == b.size() * sizeof(char16_t) && a == b;
                        push({ValTag::I32, ok ? 1u : 0u}, ins.il);
                        break;
                    }
                    default:
                        fail_at(3, method, ins.il, "unbound queue call edge");
                    }
                    break;
                }
                case 0x2a: { // ret
                    Val result{};
                    if (top) {
                        result = pop(ins.il);
                        if (top) fail_at(3, method, ins.il, "extra values on queue return stack");
                    }
                    return result;
                }
                default:
                    fail_at(5, method, ins.il, "unsupported queue IL instruction");
                }
            }
            fail_at(3, method, static_cast<uint32_t>(method.il_size), "missing queue return");
        }
    };
};

LinkedQueue::LinkedQueue(const Module& core, const LinkedTarget& closed, Entry entry)
    : entry_(entry) {
    require(linked_core_module(core) && closed.image == &core.image && !closed.inherited && closed.method &&
            &definition(core, closed.method->token) == closed.method &&
            closed.arguments.declaring.size() == 1 && closed.arguments.method.empty() &&
            closed.arguments.enum_types.empty(), "invalid Queue<T> closure");
    element_ = closed.arguments.declaring.front();
    require(element_ == 8 || element_ == 14 || element_ == 28, "unsupported Queue<T> element");

    const auto& method = *closed.method;
    const auto& t = core.tables;
    const auto sig_blob = t.blob(t.get(6, method.token & mask, 4));
    const auto matches_sig = [&](std::initializer_list<uint8_t> expected) {
        return sig_blob.size == expected.size() &&
               std::equal(expected.begin(), expected.end(), core.image.bytes.data() + sig_blob.offset);
    };

    const Type elem_t = element_type();
    const Type byref_t = element_ == 8 ? Type{Kind::ByRef} :
                         element_ == 14 ? Type{Kind::ReferenceAddress} :
                         Type{Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Object)};
    const Type arr_t = element_ == 8 ? Type{Kind::Array} :
                       element_ == 14 ? Type{Kind::StringArray} : Type{Kind::ObjectArray};
    const Type i32_t{Kind::I32};

    switch (entry_) {
    case Entry::CtorEmpty:
        require(method.name == ".ctor" && method.flags == 0x1886 && matches_sig({0x20, 0, 1}), "invalid Queue..ctor()");
        signature_ = {{}, {}, true};
        break;
    case Entry::CtorCap:
        require(method.name == ".ctor" && method.flags == 0x1886 && matches_sig({0x20, 1, 1, 8}), "invalid Queue..ctor(int)");
        signature_ = {{}, {i32_t}, true};
        break;
    case Entry::GetCount:
        require(method.name == "get_Count" && method.flags == 0x09e6 && matches_sig({0x20, 0, 8}), "invalid Queue.get_Count");
        signature_ = {i32_t, {}, true};
        break;
    case Entry::GetCapacity:
        require(method.name == "get_Capacity" && method.flags == 0x0886 && matches_sig({0x20, 0, 8}), "invalid Queue.get_Capacity");
        signature_ = {i32_t, {}, true};
        break;
    case Entry::Enqueue:
        require(method.name == "Enqueue" && method.flags == 0x0086 && matches_sig({0x20, 1, 1, 0x13, 0}), "invalid Queue.Enqueue");
        signature_ = {{}, {elem_t}, true};
        break;
    case Entry::Dequeue:
        require(method.name == "Dequeue" && method.flags == 0x0086 && matches_sig({0x20, 0, 0x13, 0}), "invalid Queue.Dequeue");
        signature_ = {elem_t, {}, true};
        break;
    case Entry::TryDequeue:
        require(method.name == "TryDequeue" && method.flags == 0x0086 && matches_sig({0x20, 1, 2, 0x10, 0x13, 0}), "invalid Queue.TryDequeue");
        signature_ = {i32_t, {byref_t}, true};
        break;
    case Entry::Peek:
        require(method.name == "Peek" && method.flags == 0x0086 && matches_sig({0x20, 0, 0x13, 0}), "invalid Queue.Peek");
        signature_ = {elem_t, {}, true};
        break;
    case Entry::TryPeek:
        require(method.name == "TryPeek" && method.flags == 0x0086 && matches_sig({0x20, 1, 2, 0x10, 0x13, 0}), "invalid Queue.TryPeek");
        signature_ = {i32_t, {byref_t}, true};
        break;
    case Entry::Clear:
        require(method.name == "Clear" && method.flags == 0x0086 && matches_sig({0x20, 0, 1}), "invalid Queue.Clear");
        signature_ = {{}, {}, true};
        break;
    case Entry::Contains:
        require(method.name == "Contains" && method.flags == 0x0086 && matches_sig({0x20, 1, 2, 0x13, 0}), "invalid Queue.Contains");
        signature_ = {i32_t, {elem_t}, true};
        break;
    case Entry::EnsureCapacity:
        require(method.name == "EnsureCapacity" && method.flags == 0x0086 && matches_sig({0x20, 1, 8, 8}), "invalid Queue.EnsureCapacity");
        signature_ = {i32_t, {i32_t}, true};
        break;
    case Entry::Trim:
        require(method.name == "TrimExcess" && method.flags == 0x0086 && matches_sig({0x20, 0, 1}), "invalid Queue.TrimExcess()");
        signature_ = {{}, {}, true};
        break;
    case Entry::TrimCap:
        require(method.name == "TrimExcess" && method.flags == 0x0086 && matches_sig({0x20, 1, 1, 8}), "invalid Queue.TrimExcess(int)");
        signature_ = {{}, {i32_t}, true};
        break;
    case Entry::ToArray:
        require(method.name == "ToArray" && method.flags == 0x0086 && matches_sig({0x20, 0, 0x1d, 0x13, 0}), "invalid Queue.ToArray");
        signature_ = {arr_t, {}, true};
        break;
    case Entry::CopyTo:
        require(method.name == "CopyTo" && method.flags == 0x0086 && matches_sig({0x20, 2, 1, 0x1d, 0x13, 0, 8}), "invalid Queue.CopyTo");
        signature_ = {{}, {arr_t, i32_t}, true};
        break;
    default:
        throw metadata::ParseError{5, 0, "unsupported Queue<T> entry"};
    }

    auto graph = std::make_shared<Graph>();
    graph->element = element_;
    Graph::Binder binder(*graph, core, entry_);
    binder.load_queue_layout(method);
    binder.bind_body(Graph::Root, method);
    graph_ = std::move(graph);
}



const Method& LinkedQueue::target() const noexcept { return *graph_->bodies[Graph::Root].fn.method; }
const Image& LinkedQueue::image() const noexcept { return *graph_->bodies[Graph::Root].fn.origin; }
size_t LinkedQueue::bytes() const noexcept { return graph_->bytes(); }

interp::Result LinkedQueue::execute(QueueContext& ctx, uint32_t receiver,
                                    QueueItem arg0, int32_t arg1,
                                    QueueItem& returned, QueueItem& out_value,
                                    QueueException& fault,
                                    const interp::Options& options, Trace* trace) const {
    if (trace) trace->used = 0;
    returned = {};
    out_value = {};
    fault = {};
    interp::Result result;
    std::optional<IntLists::QueueIntStorage> int_storage;
    QueueRefSlot* ref_slot = nullptr;
    try {
        if (element_ == 8) {
            int_storage.emplace(ctx.int_lists->queue_storage(receiver));
        } else {
            ref_slot = &ctx.ref_queues->get(receiver, element_);
        }
    } catch (const StorageError& err) {
        result.status = err.status;
        result.reason = err.reason;
        result.image = &image();
        result.method = &target();
        return result;
    }
    const uint32_t init_tail = int_storage && int_storage->capacity
        ? (int_storage->head + int_storage->count) % int_storage->capacity : 0u;
    Graph::Execution exec{*graph_, &ctx, int_storage ? &*int_storage : nullptr, init_tail, ref_slot, false, options, trace};
    try {
        std::array<Graph::Val, 6> args{};
        args[0] = {Graph::ValTag::This};
        if (entry_ == Entry::CtorCap || entry_ == Entry::EnsureCapacity || entry_ == Entry::TrimCap) {
            args[1] = {Graph::ValTag::I32, arg0.bits};
        } else if (entry_ == Entry::Enqueue || entry_ == Entry::Contains) {
            args[1] = {Graph::ValTag::Elem, arg0.bits, arg0.kind};
        } else if (entry_ == Entry::TryDequeue || entry_ == Entry::TryPeek) {
            args[1] = {Graph::ValTag::OutByRef};
        } else if (entry_ == Entry::CopyTo) {
            args[1] = {Graph::ValTag::QueueArray, arg0.bits, arg0.bits ? arg0.kind : Kind::Null};
            args[2] = {Graph::ValTag::I32, static_cast<uint32_t>(arg1)};
        }
        const auto val = exec.run_body(Graph::Root, args, 1, entry_ == Entry::ToArray);
        out_value = exec.out_value;
        if (val.tag == Graph::ValTag::I32) {
            result.value = static_cast<int32_t>(static_cast<uint32_t>(val.bits));
            returned = {static_cast<uint32_t>(val.bits), Kind::I32};
        } else if (val.tag == Graph::ValTag::Elem) {
            returned = {static_cast<uint32_t>(val.bits), val.bits ? val.kind : (element_ == 8 ? Kind::I32 : Kind::Null)};
            if (element_ == 8) result.value = static_cast<int32_t>(returned.bits);
        } else if (val.tag == Graph::ValTag::QueueArray) {
            returned = {static_cast<uint32_t>(val.bits), val.kind};
        }
    } catch (const StorageError& err) {
        result.status = err.status;
        result.reason = err.reason;
        result.image = &image();
        result.method = &target();
        result.il_offset = 0;
    } catch (const ir::Error& err) {
        result.status = err.status;
        result.reason = err.reason;
        result.image = err.image ? err.image : &image();
        result.method = &result.image->methods.at((err.token & mask) - 1);
        result.il_offset = err.il_offset;
        fault = std::move(exec.fault);
    }
    result.steps = exec.steps;
    return result;
}

interp::Result LinkedQueue::execute_null(QueueContext& ctx, QueueItem arg0, int32_t arg1,
                                         QueueException& fault,
                                         const interp::Options& options, Trace* trace) const {
    if (trace) trace->used = 0;
    fault = {};
    interp::Result result;
    Graph::Execution exec{*graph_, &ctx, nullptr, 0u, nullptr, true, options, trace};
    try {
        std::array<Graph::Val, 6> args{};
        args[0] = {Graph::ValTag::This};
        if (entry_ == Entry::CtorCap || entry_ == Entry::EnsureCapacity || entry_ == Entry::TrimCap) {
            args[1] = {Graph::ValTag::I32, arg0.bits};
        } else if (entry_ == Entry::Enqueue || entry_ == Entry::Contains) {
            args[1] = {Graph::ValTag::Elem, arg0.bits, arg0.kind};
        } else if (entry_ == Entry::TryDequeue || entry_ == Entry::TryPeek) {
            args[1] = {Graph::ValTag::OutByRef};
        } else if (entry_ == Entry::CopyTo) {
            args[1] = {Graph::ValTag::QueueArray, arg0.bits, arg0.bits ? arg0.kind : Kind::Null};
            args[2] = {Graph::ValTag::I32, static_cast<uint32_t>(arg1)};
        }
        (void)exec.run_body(Graph::Root, args, 1, entry_ == Entry::ToArray);
        result.status = 3;
        result.reason = "null Queue<T> call returned";
        result.image = &image();
        result.method = &target();
    } catch (const StorageError& err) {
        result.status = err.status;
        result.reason = err.reason;
        result.image = &image();
        result.method = &target();
    } catch (const ir::Error& err) {
        result.status = err.status;
        result.reason = err.reason;
        result.image = err.image ? err.image : &image();
        result.method = &result.image->methods.at((err.token & mask) - 1);
        result.il_offset = err.il_offset;
        fault = std::move(exec.fault);
    }
    result.steps = exec.steps;
    return result;
}
