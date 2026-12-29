// List<Int32> insertion and range mutation. Keep the ICollection<Int32>
// projection separate from dispatch to verified local enumerators.
struct LinkedListItem::Insertion {
    enum Part : uint8_t {
        Entry, Grow, Capacity, ListCount, ListCopy, ArrayCount, ArrayCopy, ViewCount, ViewCopy, Parts,
        Copy3, Copy5, BadIndex, BadSource, AppendGrow, AsArray
    };
    std::array<Function, Parts> bodies{};
    std::map<uint32_t, Part> calls;
    ArrayMove move;
    const Method* cast = nullptr;
    uint32_t collection = 0;
    uint32_t collection_spec = 0;
    uint32_t view_field = 0;
    const Method* collection_count = nullptr;
    const Method* collection_copy = nullptr;
    size_t fallback = 0;
    uint32_t enumerable = 0, enumerator = 0;
    enum Slot : uint8_t {
        Open = Enumeration::Open, Move = Enumeration::Move,
        Current = Enumeration::Current, Close = Enumeration::Close, Put, Slots
    };
    struct Edge { const Instruction* site = nullptr; const Method* method = nullptr; };
    std::array<Edge, Slots> slots{};
    std::shared_ptr<const LinkedListAdd> add;
    std::shared_ptr<const LinkedListItem> insert;

    size_t bytes() const {
        size_t total = move.bytes();
        if (add) total += add->bytes();
        if (insert) total += insert->bytes();
        for (const auto& fn : bodies) if (fn.method) total += fn.method->il_size;
        return total;
    }

    static bool sequence(const Module& core, const metadata::TypeNode& type, std::string_view name) {
        if (type.kind != E::GenericInst || type.children.size() != 2 || type.children[0].kind != E::Class ||
            !variable(type.children[1])) return false;
        const auto owner = type.children[0].type_token;
        const auto cls = core.classes.find(owner);
        const auto& t = core.tables;
        return owner >> 24 == 2 && cls != core.classes.end() && cls->second.generic &&
               !cls->second.enclosing && !cls->second.initializer && (cls->second.attributes & 0x20u) &&
               t.string(t.get(2, owner & mask, 1)) == name &&
               t.string(t.get(2, owner & mask, 2)) == "System.Collections.Generic" &&
               metadata::MethodSignatureReader(core.pe, t).type_arity(owner) == 1;
    }

    struct Binder {
        const Module& core;
        const metadata::Tables& t;
        LinkedListItem& list;
        Insertion& plan;
        uint32_t owner;

        bool matches(metadata::FileRange blob, std::initializer_list<uint8_t> signature) const {
            return blob.size == signature.size() &&
                   std::equal(signature.begin(), signature.end(), core.image.bytes.data() + blob.offset);
        }

        const Method& find(uint32_t type, std::string_view name, uint16_t flags,
                           std::initializer_list<uint8_t> signature) const {
            const auto row = type & mask;
            const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
            const Method* found = nullptr;
            for (auto i = t.get(2, row, 5); i < end; ++i) {
                if (t.string(t.get(6, i, 3)) != name || !matches(t.blob(t.get(6, i, 4)), signature)) continue;
                const auto& method = definition(core, 0x06000000u | i);
                require(!found && method.flags == flags && !(method.impl_flags & ~0x0348u) &&
                        core.owners.at(method.token) == type, "ambiguous or invalid list dependency");
                const auto sig = metadata::MethodSignatureReader(core.pe, t).read(method.token);
                require(sig.signature.children.size() == method.parameter_count + 1u, "list call arity");
                found = &method;
            }
            require(found, "missing list dependency");
            return *found;
        }

        void body(Part id, const Method& method) {
            auto& fn = id == Entry ? list.body_ : plan.bodies[id];
            const auto header = core.pe.method_body(method.rva, t.offset(6, method.token & mask, 0),
                                                   {t.count(1), t.count(2), t.count(27)});
            const bool range = id == Entry && list.range();
            const auto count = range ? 3u : id == Grow ? 2u : id == Capacity || id == ArrayCopy ? 1u : 0u;
            require(!fn.method && header.has_sections == range && method.has_sections == range &&
                    header.il.offset == method.il_offset && header.il.size == method.il_size &&
                    method.il_size && method.il_size <= 512 && header.max_stack == method.max_stack &&
                    method.max_stack <= stack_limit && header.local_signature == method.local_signature &&
                    method.local_count == count && (count ? method.local_signature >> 24 == 17 :
                    !method.local_signature), "invalid list insertion frame");
            if (count) {
                const auto sig = t.blob(t.get(17, method.local_signature & mask, 0));
                const auto locals = metadata::decode_local_signature_tree(core.image.bytes.data() + sig.offset,
                    sig.size, sig.offset,
                    {t.count(2), t.count(1), id == ArrayCopy ? 0u : 1u, id == ArrayCopy ? 1u : 0u});
                require(locals.size() == count, "invalid insertion local count");
                if (range) {
                    require(sequence(core, locals[0], "ICollection`1") && locals[1].kind == E::I4 &&
                            sequence(core, locals[2], "IEnumerator`1"), "invalid range insertion locals");
                    plan.collection = locals[0].children.front().type_token;
                    plan.enumerator = locals[2].children.front().type_token;
                } else {
                    require(id == ArrayCopy || locals[0].kind == E::I4, "invalid capacity local");
                    if (id == Grow || id == ArrayCopy) {
                        const auto& array = locals.back();
                        require(array.kind == E::SzArray && array.children.size() == 1 &&
                                array.children[0].kind == (id == Grow ? E::Var : E::MethodVar) &&
                                !array.children[0].variable, "invalid insertion array local");
                    }
                }
            }
            fn.method = &method;
            fn.owner = core.owners.at(method.token);
            fn.origin = &core.image;
            decode(core, fn);
            if (range) {
                decode_handlers(core, fn);
                require(fn.handlers.size() == 1, "invalid range insertion protected regions");
                const auto& eh = fn.handlers.front();
                require(!eh.fault && !eh.catch_type && eh.filter == UINT32_MAX && eh.end == eh.handler &&
                        eh.handler_end + 1 == fn.code.size() && fn.code[eh.handler_end].op == 0x2a,
                        "unsupported range insertion handler");
            }
        }

#include "vm/typed/linked_list_view.inc"

        void collection_methods() {
            const auto& fn = list.body_;
            const auto& eh = fn.handlers.front();
            uint32_t spec = 0;
            for (const auto& ins : fn.code) {
                if (ins.op == 0x75) {
                    const auto type = metadata::read_type_spec(core.pe, t, ins.operand, {1, 0});
                    require(!spec && sequence(core, type.type, "ICollection`1") &&
                            type.type.children.front().type_token == plan.collection,
                            "wrong insertion collection test");
                    spec = ins.operand;
                }
                if (ins.op == (list.append() ? 0x2cu : 0x39u) && !plan.fallback) {
                    require(!plan.fallback && ins.target && ins.target < eh.begin &&
                            fn.code[ins.target - 1].op == 0x2a && fn.code[ins.target].op == (list.append() ? 3u : 4u),
                            "invalid range insertion fallback");
                    plan.fallback = ins.target;
                }
            }
            require(spec && plan.fallback, "missing range collection test");
            plan.collection_spec = spec;
            verify_collection(owner);
            uint32_t helper_type = 0, view_type = 0;
            for (uint32_t i = 1; i <= t.count(2); ++i) {
                if (t.string(t.get(2, i, 1)) == "ReadOnlyCollection`1" &&
                    t.string(t.get(2, i, 2)) == "System.Collections.ObjectModel") {
                    require(!view_type, "ambiguous read-only collection type");
                    view_type = 0x02000000u | i;
                }
                if (t.string(t.get(2, i, 1)) != "SZArrayHelper" || t.string(t.get(2, i, 2)) != "System") continue;
                require(!helper_type && Run::system_type(core, 0x02000000u | i, "SZArrayHelper") &&
                        t.get(2, i, 0) == 0x100100, "wrong SZArrayHelper owner");
                helper_type = 0x02000000u | i;
            }
            require(helper_type, "missing array helper");
            body(ListCount, find(owner, "get_Count", 0x9e6, {0x20, 0, 8}));
            body(ListCopy, find(owner, "CopyTo", 0x1e6, {0x20, 2, 1, 0x1d, 0x13, 0, 8}));
            body(ArrayCount, find(helper_type, "get_Count", 0x83, {0x30, 1, 0, 8}));
            body(ArrayCopy, find(helper_type, "CopyTo", 0x81, {0x30, 1, 2, 1, 0x1d, 0x1e, 0, 8}));
            metadata::TypeNode integer;
            integer.kind = E::I4;
            metadata::validate_generic_constraints(core.pe, t, plan.collection, {integer});
            require(view_type, "missing read-only collection type");
            view_methods(view_type, integer);
            for (Part id : {ArrayCount, ArrayCopy})
                metadata::validate_generic_method_constraints(core.pe, t, plan.bodies[id].method->token, {}, {integer});
        }

#include "vm/typed/linked_list_cursor.inc"

        bool explicit_collection_member(uint32_t coded, uint32_t spec) const {
            const auto row = coded >> 1;
            const auto name = (coded & 1u) ? t.string(t.get(10, row, 1)) : t.string(t.get(6, row, 3));
            if (name != "get_Count" && name != "CopyTo") return false;
            if (!(coded & 1u)) return core.owners.at(0x06000000u | row) == plan.collection;
            return t.get(10, row, 0) == (((spec & mask) << 3) | 4u);
        }

        void fields() {
            const auto& root = list.target();
            for (const auto& ins : list.body_.code) {
                if (ins.op != 0x7b || !linked_list_load(core, root, ins.il, LinkedField::ListSize)) continue;
                require(!list.size_field_ || list.size_field_ == ins.operand, "ambiguous insertion size");
                list.size_field_ = ins.operand;
            }
            require(list.size_field_, "missing insertion size");
            const auto parent = t.get(10, list.size_field_ & mask, 0);
            for (const auto& ins : list.body_.code) {
                if ((ins.op != 0x7b && ins.op != 0x7d) || ins.operand == list.size_field_) continue;
                const auto row = ins.operand & mask;
                require(ins.operand >> 24 == 10 && row && row <= t.count(10) && t.get(10, row, 0) == parent,
                        "invalid insertion field owner");
                if (array_field(core, ins.operand, list.size_field_)) {
                    require(!list.items_field_ || list.items_field_ == ins.operand, "ambiguous insertion items");
                    list.items_field_ = ins.operand;
                } else {
                    require(t.string(t.get(10, row, 1)) == "_version" && matches(t.blob(t.get(10, row, 2)), {6, 8}) &&
                            (!list.version_field_ || list.version_field_ == ins.operand), "invalid insertion version");
                    list.version_field_ = ins.operand;
                }
            }
            require(list.version_field_ && list.items_field_, "missing insertion field");
        }

        Part member(Part caller, const Instruction& ins) const {
            const auto row = ins.operand & mask;
            require(row && row <= t.count(10), "invalid list dependency row");
            const auto parent = t.get(10, row, 0);
            const auto name = t.string(t.get(10, row, 1));
            const auto blob = t.blob(t.get(10, row, 2));
            if (ins.op == 0x6f) {
                require((caller == Entry || caller == ViewCount || caller == ViewCopy) &&
                        list.range() && parent == (((plan.collection_spec & mask) << 3) | 4u),
                        "invalid insertion interface call");
                const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {1, 0});
                require(sequence(core, spec.type, "ICollection`1") &&
                        spec.type.children[0].type_token == plan.collection, "wrong insertion interface");
                if (name == "get_Count" && matches(blob, {0x20, 0, 8})) {
                    plan.collection_count = &find(plan.collection, name, 0xdc6, {0x20, 0, 8});
                    return ListCount;
                }
                require(name == "CopyTo" && matches(blob, {0x20, 2, 1, 0x1d, 0x13, 0, 8}),
                        "unsupported insertion interface member");
                plan.collection_copy = &find(plan.collection, name, 0x5c6, {0x20, 2, 1, 0x1d, 0x13, 0, 8});
                return ListCopy;
            }
            require(parent == t.get(10, list.size_field_ & mask, 0), "invalid insertion call owner");
            if (caller == Entry && list.append()) {
                const auto& grow = *plan.add->bodies_[LinkedListAdd::Grow].fn.method;
                require(name == grow.name && matches(blob, {0x20, 1, 1, 8}), "invalid list append growth");
                return AppendGrow;
            }
            if (caller == Entry && name == "GrowForInsertion" && matches(blob, {0x20, 2, 1, 8, 8})) return Grow;
            require(caller == Grow && name == "GetNewCapacity" && matches(blob, {0x20, 1, 8, 8}),
                    "invalid insertion capacity call");
            return Capacity;
        }

        Part cast(const Instruction& ins) {
            const auto spec = metadata::read_method_spec(core.pe, t, ins.operand, {0, 1});
            const auto& method = definition(core, spec.method_token);
            const auto type = core.owners.at(method.token);
            const auto& cls = core.classes.at(type);
            require(method.name == "As" && method.flags == 0x96 && linked_static_body(method) &&
                    !cls.generic && !cls.initializer && !cls.enclosing &&
                    t.string(t.get(2, type & mask, 1)) == "Unsafe" &&
                    t.string(t.get(2, type & mask, 2)) == "System.Runtime.CompilerServices" &&
                    matches(t.blob(t.get(6, method.token & mask, 4)), {0x10, 1, 1, 0x1e, 0, 0x1c}) &&
                    spec.arguments.size() == 1 && spec.arguments[0].kind == E::SzArray &&
                    spec.arguments[0].children.size() == 1 && spec.arguments[0].children[0].kind == E::MethodVar &&
                    !spec.arguments[0].children[0].variable && (!plan.cast || plan.cast == &method),
                    "invalid array helper projection");
            auto closed = spec.arguments;
            closed[0].children[0].kind = E::I4;
            metadata::validate_generic_method_constraints(core.pe, t, method.token, {}, closed);
            plan.cast = &method;
            return AsArray;
        }

        Part call(Part caller, const Method& method, const Instruction& ins) {
            if (ins.operand >> 24 == 10) return member(caller, ins);
            require(ins.op == 0x28, "wrong list implementation dispatch");
            if (caller == ArrayCount || (caller == ArrayCopy && ins.operand >> 24 == 43)) return cast(ins);
            const auto& child = definition(core, ins.operand);
            const auto type = core.owners.at(child.token);
            if (Run::system_type(core, type, "ThrowHelper")) {
                require(caller == Entry && linked_static_body(child), "unexpected insertion throw");
                if (child.name == "ThrowArgumentNullException") {
                    require(list.range() && !list.null_helper_, "unexpected insertion source exception");
                    list.null_helper_ = &child;
                    return BadSource;
                }
                require(!list.helper_, "duplicate insertion index exception");
                list.helper_ = &child;
                return BadIndex;
            }
            const auto sig = metadata::MethodSignatureReader(core.pe, t).read(child.token);
            const auto& args = sig.signature.children;
            require(Run::system_type(core, type, "Array") && child.name == "Copy" && child.flags == 0x96 &&
                    linked_static_body(child) && !sig.generic_arity && !sig.signature.calling_convention &&
                    args.size() == child.parameter_count + 1u && (args.size() == 4 || args.size() == 6) &&
                    args[0].kind == E::Void && args[1].kind == E::Class && args[1].type_token == type &&
                    args.back().kind == E::I4, "invalid insertion copy signature");
            const bool prefix = args.size() == 4;
            if (prefix) {
                require(caller == Grow && args[2].kind == E::Class && args[2].type_token == type,
                        "invalid insertion prefix copy");
            } else {
                require((caller == Entry || caller == Grow || caller == ListCopy || caller == ArrayCopy) &&
                        args[2].kind == E::I4 && args[3].kind == E::Class && args[3].type_token == type &&
                        args[4].kind == E::I4, "invalid insertion range copy");
            }
            const auto overload = prefix ? ArrayMove::Prefix : ArrayMove::Copy;
            if (!plan.move.bodies[overload].method) plan.move.bind(core, method, ins, child, overload);
            require(plan.move.bodies[overload].method == &child, "ambiguous insertion copy");
            return prefix ? Copy3 : Copy5;
        }

        void bind(Part id) {
            const auto& fn = id == Entry ? list.body_ : plan.bodies[id];
            std::array<size_t, AsArray + 1> counts{};
            for (size_t pc = 0; pc < fn.code.size(); ++pc) {
                const auto& ins = fn.code[pc];
                require(!ins.constraint && !ins.tail && !ins.alignment && !ins.read_only && !ins.is_volatile,
                        "unexpected insertion prefix");
                if (id == Entry && list.range() && pc >= plan.fallback && pc < fn.handlers[0].handler_end) continue;
                const auto token = ins.operand;
                if (ins.op == 0x7b || ins.op == 0x7d) {
                    const bool items = token == list.items_field_;
                    const bool size = token == list.size_field_;
                    require((items && (id == Entry || id == Grow || id == Capacity || id == ListCopy)) ||
                            (size && (id == Entry || id == Grow || id == ListCount || id == ListCopy)) ||
                            (token == plan.view_field && (id == ViewCount || id == ViewCopy)) ||
                            (token == list.version_field_ && id == Entry), "unexpected insertion field");
                    require(ins.op != 0x7d || (items ? id == Grow : id == Entry), "invalid insertion field store");
                }
                if (ins.op == 0xa4 || ins.op == 0x8d) {
                    require((ins.op == 0xa4 ? id == Entry && !list.range() : id == Grow) &&
                            variable(metadata::read_type_spec(core.pe, t, token, {1, 0}).type),
                            "invalid insertion array element");
                }
                if (ins.op != 0x28 && ins.op != 0x6f) continue;
                const auto target = call(id, *fn.method, ins);
                ++counts[target];
                require(plan.calls.emplace(token, target).first->second == target, "conflicting insertion call");
            }
            if (id == Entry && list.append()) {
                require(counts[AppendGrow] == 1 && counts[ListCopy] == 1 && counts[ListCount] == 1 &&
                        counts[BadSource] == 1 && !counts[BadIndex] && !counts[Copy5], "incomplete range append");
            } else if (id == Entry) {
                require(counts[Grow] == 1 && counts[BadIndex] == 1 && counts[Copy5] == (list.range() ? 3u : 1u) &&
                        (!list.range() || (counts[ListCopy] == 1 && counts[ListCount] == 1 && counts[BadSource] == 1)),
                        "incomplete insertion graph");
            }
            if (id == Grow)
                require(counts[Capacity] == 1 && counts[Copy3] == 1 && counts[Copy5] == 1,
                        "incomplete insertion growth");
            if (id == ViewCount || id == ViewCopy)
                require(counts[id == ViewCount ? ListCount : ListCopy] == 1, "wrong read-only collection call");
            if (id == ArrayCopy || id == ArrayCount)
                require(counts[AsArray] == 1, "missing array projection");
            if (id == ListCopy || id == ArrayCopy)
                require(counts[Copy5] == 1, "missing collection copy");
        }
    };

    struct Execution {
        const Insertion& plan;
        const LinkedListItem& list;
        LinkedListItem* binder;
        const Module* core;
        IntLists* lists;
        uint32_t receiver;
        Kind source;
        uint32_t id;
        Storage* arrays;
        interp::Result& result;
        const interp::Options& options;
        Trace* trace;
        Enumeration* cursor = nullptr;
        const Collection* projection = nullptr;
        std::vector<int32_t> replacement{};
        bool replaced = false;

        enum class Tag { Empty, This, Source, Collection, Items, Incoming, Fresh, Int, Wide, Length };
        enum class Origin {
            Other, Index, Input, Size, Constant, Version, Added, NewSize, NextVersion, CheckedSize,
            NewCapacity, AfterGap, Tail, TwiceIndex
        };
        struct Word {
            Tag tag = Tag::Empty;
            uint64_t bits = 0;
            Origin origin = Origin::Other;
            uint32_t integer() const { return static_cast<uint32_t>(bits); }
        };
        struct Frame {
            std::array<Word, stack_limit> stack{};
            std::array<Word, 3> locals{};
            size_t top = 0;
            bool reached = false;
            bool nonnull = false;
            bool checked = false;
            bool size_stored = false;
            bool version_stored = false;
            bool element_stored = false;
            bool empty = false;
            bool installed = false;
            unsigned self_stage = 0;
        };

        uint32_t fail(int32_t status, const Method& method, uint32_t il, const char* reason) {
            result.status = status;
            result.method = &method;
            result.image = &list.image();
            result.il_offset = il;
            result.reason = reason;
            return 0;
        }

        void event(const Method& method, const Instruction& site, const Method& child, const char* action) {
            if (trace) trace->at(trace->used++) = {&method, &site, &child, action};
        }

        uint32_t call(Part target, const Method& method, const Instruction& site,
                      uint32_t first, uint32_t second, uint32_t depth) {
            if (binder) return 0;
            if (depth >= options.max_depth) return fail(7, method, site.il, "insertion call depth");
            const auto& child = *plan.bodies.at(target).method;
            const ir::Instruction call_site{ir::Op::Call, site.il, 0, 0, child.parameter_count, target, site.operand};
            if (options.on_safepoint) options.on_safepoint(options.user, method, call_site, depth);
            if (options.on_call) options.on_call(options.user, method, call_site, child);
            event(method, site, child, "enter");
            if (options.on_enter) options.on_enter(options.user, child, depth + 1);
            const auto answer = run(target, first, second, depth + 1);
            if (!result.status || result.status == 6)
                event(method, site, child, result.status ? "unwind" : "return");
            return answer;
        }

        void fault(Part target, const Method& method, const Instruction& ins, uint32_t depth, Word a, Word b) {
            const bool null = target == BadSource;
            const bool arguments = null || !list.range();
            require(!arguments || (a.origin == Origin::Constant && (null || b.origin == Origin::Constant)),
                    "insertion exception selector must be a literal");
            Run::Value first, second;
            if (arguments) first = {Run::Tag::Number, a.integer()};
            if (arguments && !null) second = {Run::Tag::Number, b.integer()};
            interp::Result checked;
            Run{list, core, binder, binder ? checked : result, options, trace}.call(
                method, ins, null ? NullThrow : Throw, depth, first, second);
            if (binder) {
                require(checked.status == 6 && checked.method == (null ? list.null_helper_ : list.helper_) &&
                        (null ? list.services_[NullCtor - Lookup] != nullptr :
                         list.services_[0] && list.services_[1]) &&
                        std::all_of(list.functions_.begin() + (null ? NullThrow : Throw),
                                    list.functions_.begin() + (null ? Count : NullThrow),
                                    [](const auto& fn) { return fn.method; }), "incomplete insertion exception");
            }
        }

        uint32_t backing() const {
            return source == Kind::ReadOnlyArray ? projection->id : id;
        }

        bool array_backing() const {
            return source == Kind::Array ||
                   (source == Kind::ReadOnlyArray && projection->backing == Kind::Array);
        }

        // Project the existing VM-owned query through the validated slots.
        // Record these as services. Only actual arrays enter SZArrayHelper.
        uint32_t query(Part target, const Method& method, const Instruction& site, uint32_t offset) {
            const bool count = target == ListCount;
            event(method, site, count ? *plan.collection_count : *plan.collection_copy, "service");
            const auto length = static_cast<uint32_t>(projection->count);
            if (count) return length;
            const auto extent = lists->items(receiver).size();
            if (offset > extent || length > extent - offset)
                return fail(3, method, site.il, "invalid query destination");
            const auto items = projection->snapshot();
            if (items.size() != length) return fail(3, method, site.il, "query extent changed");
            auto& data = lists->add_storage(receiver).data;
            require(data.size() == extent, "stale query destination");
            std::copy(items.begin(), items.end(), data.begin() + offset);
            return 0;
        }

        ArrayMove::Endpoint endpoint(Tag tag) {
            if (tag == Tag::Fresh) return {0, &replacement};
            if (tag == Tag::Incoming) return {backing(), nullptr, array_backing() ? arrays : nullptr};
            require(tag == Tag::Items, "invalid insertion buffer");
            return {receiver};
        }

#include "vm/typed/linked_list_enumerate.inc"

        // The two successors of the collection test have disjoint stacks.
        // Verify the loop including its protected region independently.
        uint32_t run(Part part, uint32_t first, uint32_t second, uint32_t depth) {
            const auto& fn = part == Entry ? list.body_ : plan.bodies[part];
            const auto& method = *fn.method;
            Frame frame;
            frame.reached = true;
            frame.nonnull = part != Entry || !list.range();
            frame.checked = part != Entry || list.append();
            std::vector<Frame> incoming;
            if (binder) {
                incoming.resize(fn.code.size());
                incoming.at(0) = frame;
            }
            const auto merge = [&](size_t target) {
                require(target < incoming.size(), "insertion branch outside body");
                auto& dest = incoming[target];
                if (!dest.reached) {
                    dest = frame;
                    return;
                }
                require(dest.top == frame.top && dest.checked == frame.checked && dest.nonnull == frame.nonnull &&
                        dest.size_stored == frame.size_stored && dest.version_stored == frame.version_stored &&
                        dest.element_stored == frame.element_stored && dest.empty == frame.empty &&
                        dest.installed == frame.installed && dest.self_stage == frame.self_stage,
                        "insertion guard or stack mismatch");
                const auto join = [](Word& a, const Word& b) {
                    if (a.origin != b.origin || a.bits != b.bits) a.origin = Origin::Other;
                    if (a.tag != b.tag) a = {};
                };
                for (size_t i = 0; i < frame.top; ++i) {
                    join(dest.stack[i], frame.stack[i]);
                    require(dest.stack[i].tag != Tag::Empty, "insertion stack type mismatch");
                }
                for (size_t i = 0; i < frame.locals.size(); ++i) join(dest.locals[i], frame.locals[i]);
            };
            const auto push = [&](Tag tag, uint64_t bits = 0, Origin origin = Origin::Other) {
                require(tag != Tag::Empty && frame.top < method.max_stack, "insertion stack overflow");
                frame.stack[frame.top++] = {tag, bits, origin};
            };
            const auto pop = [&] {
                require(frame.top, "empty insertion stack");
                return frame.stack[--frame.top];
            };
            const auto take = [&](Tag tag) {
                const auto value_word = pop();
                require(value_word.tag == tag, "insertion stack mismatch");
                return value_word;
            };
            const auto integer = [&]() { return take(Tag::Int).integer(); };
            const auto items = [&]() {
                const auto word = take(Tag::Items);
                require(word.bits == static_cast<uint64_t>(replaced), "stale insertion array");
            };
            const auto array_source = part == ArrayCopy || part == ArrayCount;
            const auto list_source = part == ListCount || part == ListCopy;
            size_t pc = 0;
            bool returned = false;
            while (pc < fn.code.size()) {
                if (part == Entry && list.range() && pc >= plan.fallback && pc < fn.handlers[0].handler_end) {
                    require(binder && !incoming[pc].reached, "unexpected list enumerator entry");
                    ++pc;
                    continue;
                }
                if (binder) {
                    frame = incoming[pc];
                    require(frame.reached, "unreachable insertion instruction");
                }
                const auto& ins = fn.code[pc++];
                if (!binder) {
                    if (result.steps >= options.budget) return fail(7, method, ins.il, "insertion instruction budget");
                    ++result.steps;
                }
                const auto op = ins.op;
                const auto arg = ins.operand;
                bool next = true;
                const auto branch = [&](bool taken) {
                    require(ins.target >= pc && ins.target < fn.code.size(), "invalid insertion branch");
                    if (binder) merge(ins.target);
                    else if (taken) pc = ins.target;
                };
                switch (op) {
                case 0x02:
                    push(array_source ? Tag::Source : Tag::This,
                         list_source ? backing() : part == ViewCopy || part == ViewCount ? id : receiver);
                    break;
                case 0x03:
                    require(method.parameter_count >= 1, "missing insertion argument");
                    if (part == Entry && list.append()) push(Tag::Source, id);
                    else if (part == ListCopy || part == ArrayCopy || part == ViewCopy) push(Tag::Items, replaced);
                    else push(Tag::Int, first, part == Entry || part == Grow ? Origin::Index : Origin::Other);
                    break;
                case 0x04:
                    require(method.parameter_count == 2, "missing insertion value");
                    if (part == Entry && list.range()) push(Tag::Source, id);
                    else push(Tag::Int, second, part == Entry || part == ViewCopy ? Origin::Input :
                                                    part == Grow ? Origin::Added : Origin::Other);
                    break;
                case 0x06: case 0x07: {
                    require(arg < method.local_count, "missing insertion local");
                    const auto local = frame.locals[arg];
                    push(local.tag, local.bits, local.origin);
                    break;
                }
                case 0x0a: case 0x0b: {
                    require(arg < method.local_count, "invalid insertion local");
                    const auto tag = part == Entry && !arg ? Tag::Collection : part == ArrayCopy ? Tag::Incoming :
                                     part == Grow && arg == 1 ? Tag::Fresh : Tag::Int;
                    frame.locals[arg] = take(tag);
                    break;
                }
                case 0x16: case 0x17: case 0x18: case 0x1a: case 0x1f: case 0x20:
                    push(Tag::Int, arg, Origin::Constant);
                    break;
                case 0x2b:
                    branch(true);
                    next = false;
                    break;
                case 0x2d: {
                    require(!frame.nonnull && part == Entry && list.range(), "invalid collection guard");
                    const auto test = take(Tag::Source);
                    frame.nonnull = true;
                    branch(test.bits != 0);
                    if (binder || !test.bits) frame.nonnull = false;
                    break;
                }
                case 0x39: case 0x2c: {
                    const auto test = pop();
                    if (test.tag == Tag::Collection) {
                        require(part == Entry && list.range() && ins.target == plan.fallback && frame.nonnull &&
                                frame.checked && !frame.top && (test.bits || cursor || binder),
                                "unproven collection interface");
                        if (!binder && !test.bits) {
                            cursor->remaining -= result.steps;
                            cursor->active = true;
                            return enumerate(first, depth);
                        }
                        break;
                    }
                    require(op == 0x2c && (test.tag == Tag::Length || test.tag == Tag::Int), "invalid insertion condition");
                    branch(!test.bits);
                    break;
                }
                case 0x36: {
                    const auto right = take(Tag::Int);
                    const auto left = take(Tag::Int);
                    require(part == Entry && !frame.checked && frame.nonnull && left.origin == Origin::Index &&
                            right.origin == Origin::Size, "invalid insertion index guard");
                    frame.checked = true;
                    branch(left.integer() <= right.integer());
                    if (binder || left.integer() > right.integer()) frame.checked = false;
                    break;
                }
                case 0x2e: case 0x2f: case 0x31: case 0x33: case 0x3e: {
                    const auto b = pop();
                    const auto a = pop();
                    require(frame.checked, "unguarded insertion branch");
                    if (a.tag == Tag::Wide) {
                        require(op == 0x31 && b.tag == Tag::Wide, "invalid capacity comparison");
                        branch(static_cast<int64_t>(a.bits) <= static_cast<int64_t>(b.bits));
                    } else if (a.tag == Tag::This) {
                        require(op == 0x33 && b.tag == Tag::Collection, "invalid collection identity comparison");
                        const bool self = source == Kind::IntList && a.bits == b.bits;
                        branch(!self);
                        if (binder || self) frame.self_stage = 1;
                    } else {
                        require(a.tag == Tag::Int && b.tag == Tag::Int, "invalid insertion comparison");
                        const auto x = static_cast<int32_t>(a.bits);
                        const auto y = static_cast<int32_t>(b.bits);
                        if (op == 0x3e || (list.append() && op == 0x31)) {
                            require(part == Entry && list.range() && a.origin == Origin::Added &&
                                    b.origin == Origin::Constant && !b.bits && ins.target == fn.handlers[0].handler_end,
                                    "invalid empty collection guard");
                            frame.empty = true;
                        }
                        branch(op == 0x33 ? x != y : op == 0x2e ? x == y : op == 0x2f ? x >= y : x <= y);
                        if ((op == 0x3e || (list.append() && op == 0x31)) && (binder || x > y)) frame.empty = false;
                    }
                    break;
                }
                case 0x58: case 0x59: case 0x5a: case 0xd6: {
                    const auto right = take(Tag::Int);
                    const auto left = take(Tag::Int);
                    const auto b = right.integer();
                    const auto a = left.integer();
                    Origin origin = Origin::Other;
                    if (op == 0xd6) {
                        require((part == Grow || (part == Entry && list.append())) &&
                                left.origin == Origin::Size && right.origin == Origin::Added,
                                "invalid checked insertion size");
                        origin = Origin::CheckedSize;
                    } else if (op == 0x58 && left.origin == Origin::Index &&
                               ((part == Grow || list.range()) ? right.origin == Origin::Added :
                                right.origin == Origin::Constant && b == 1)) {
                        origin = Origin::AfterGap;
                    } else if (op == 0x59 && left.origin == Origin::Size && right.origin == Origin::Index) {
                        origin = Origin::Tail;
                    } else if (op == 0x5a && left.origin == Origin::Index &&
                               right.origin == Origin::Constant && b == 2) {
                        origin = Origin::TwiceIndex;
                    } else if (op == 0x58 && left.origin == Origin::Size &&
                               (list.range() ? right.origin == Origin::Added :
                                right.origin == Origin::Constant && b == 1)) {
                        origin = Origin::NewSize;
                    } else if (op == 0x58 && left.origin == Origin::Version &&
                               right.origin == Origin::Constant && b == 1) {
                        origin = Origin::NextVersion;
                    }
                    if (op == 0xd6 && !binder) {
                        const int64_t sum = static_cast<int64_t>(static_cast<int32_t>(a)) + static_cast<int32_t>(b);
                        if (sum > INT32_MAX || sum < INT32_MIN) {
                            event(method, ins, method, "throw");
                            return fail(6, method, ins.il, "System.OverflowException");
                        }
                    }
                    push(Tag::Int, op == 0x59 ? a - b : op == 0x5a ? a * b : a + b, origin);
                    break;
                }
                case 0x69: push(Tag::Int, take(Tag::Length).integer()); break;
                case 0x6a:
                    push(Tag::Wide, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(integer()))));
                    break;
                case 0x6e: push(Tag::Wide, integer()); break;
                case 0x75:
                    require(part == Entry && list.range() && frame.nonnull && frame.checked,
                            "unguarded insertion collection test");
                    {
                        const auto handle = take(Tag::Source).bits;
                        push(Tag::Collection, cursor ? 0 : handle);
                    }
                    break;
                case 0x7b: {
                    const auto object = take(Tag::This).integer();
                    if (arg == plan.view_field && (part == ViewCount || part == ViewCopy)) {
                        require(object == id, "invalid read-only collection receiver");
                        push(Tag::Collection, backing());
                    } else if (arg == list.items_field_) {
                        require(frame.checked, "unguarded items load");
                        push(list_source ? Tag::Incoming : Tag::Items, replaced);
                    } else if (arg == list.size_field_) {
                        push(Tag::Int, binder ? 0 : lists->length(object), Origin::Size);
                    } else push(Tag::Int, binder ? 0 : lists->version(object), Origin::Version);
                    break;
                }
                case 0x7d: {
                    require(frame.checked, "unguarded insertion store");
                    const bool install = arg == list.items_field_;
                    const auto stored = take(install ? Tag::Fresh : Tag::Int);
                    require(take(Tag::This).bits == receiver, "wrong insertion receiver");
                    if (install) {
                        require(!frame.installed, "duplicate insertion array publication");
                        frame.installed = true;
                    } else if (arg == list.size_field_) {
                        require(!frame.self_stage && !frame.size_stored && stored.origin == Origin::NewSize &&
                                (list.range() || frame.element_stored), "invalid insertion size publication");
                        frame.size_stored = true;
                    } else if (arg == list.version_field_) {
                        require(frame.size_stored && !frame.version_stored && stored.origin == Origin::NextVersion,
                                "invalid insertion version publication");
                        frame.version_stored = true;
                    }
                    if (binder) break;
                    auto storage = lists->add_storage(receiver);
                    if (install) {
                        require(!replaced && replacement.size() >= storage.count, "invalid insertion backing array");
                        const auto capacity = static_cast<uint32_t>(replacement.size());
                        const auto credit = ListArrayViews::replace(storage.views, storage.data, replacement);
                        storage.allocated = storage.allocated - credit + capacity;
                        storage.capacity = capacity;
                        storage.array_key = 0;
                        replaced = true;
                    } else if (arg == list.size_field_) {
                        require(stored.integer() <= storage.capacity, "insertion size exceeds capacity");
                        storage.count = stored.integer();
                    } else storage.version = stored.integer();
                    break;
                }
                case 0x8d: {
                    const auto size = take(Tag::Int);
                    require(size.origin == Origin::NewCapacity, "unverified insertion capacity");
                    const auto count = size.integer();
                    if (!binder) {
                        require(!replaced && replacement.empty(), "duplicate insertion allocation");
                        auto storage = lists->add_storage(receiver);
                        const auto credit = ListArrayViews::credit(storage.views, storage.capacity);
                        if (count > storage.item_limit - storage.allocated + credit)
                            return fail(7, method, ins.il, "list storage limit");
                        try {
                            replacement.resize(count);
                        } catch (const std::bad_alloc&) {
                            return fail(7, method, ins.il, "list allocation failed");
                        }
                    }
                    push(Tag::Fresh);
                    break;
                }
                case 0x8e:
                    if (array_source) take(Tag::Incoming);
                    else items();
                    push(Tag::Length, binder ? 0 : array_source ? static_cast<uint32_t>(arrays->length(backing())) :
                                               lists->items(receiver).size());
                    break;
                case 0xa4: {
                    require(frame.checked, "unguarded insertion element");
                    const auto input = take(Tag::Int);
                    const auto at = take(Tag::Int);
                    require(!frame.element_stored && input.origin == Origin::Input && at.origin == Origin::Index,
                            "invalid insertion element store");
                    frame.element_stored = true;
                    const auto item = input.integer();
                    const auto index = at.integer();
                    items();
                    if (!binder) {
                        auto& data = lists->add_storage(receiver).data;
                        require(index < data.size(), "insertion array store extent");
                        data[index] = static_cast<int32_t>(item);
                    }
                    break;
                }
                case 0x28: case 0x6f: {
                    const auto target = plan.calls.at(arg);
                    if (target == BadIndex || target == BadSource) {
                        require((!frame.checked || list.append()) && frame.nonnull == (target == BadIndex),
                                "unexpected insertion throw");
                        Word a, b;
                        if (!list.range()) b = take(Tag::Int);
                        if (!list.range() || target == BadSource) a = take(Tag::Int);
                        require(!frame.top, "invalid insertion throw stack");
                        fault(target, method, ins, depth, a, b);
                        next = false;
                        if (!binder) return 0;
                        break;
                    }
                    require(frame.checked && frame.nonnull, "unguarded insertion call");
                    if (target == AsArray) {
                        take(Tag::Source);
                        event(method, ins, *plan.cast, "service");
                        push(Tag::Incoming);
                    } else if (target == AppendGrow) {
                        const auto size = take(Tag::Int);
                        require(size.origin == Origin::CheckedSize && take(Tag::This).bits == receiver,
                                "invalid list append capacity");
                        if (!binder) {
                            nested(ins, depth, true, 0, size.integer());
                            replaced = true;
                        }
                    } else if (target == Copy3 || target == Copy5) {
                        const auto count = take(Tag::Int);
                        const auto dst = target == Copy3 ? Word{} : take(Tag::Int);
                        const auto to = part == Grow ? Tag::Fresh : Tag::Items;
                        if (to == Tag::Items) items();
                        else take(to);
                        const auto src = target == Copy3 ? Word{} : take(Tag::Int);
                        const auto from = array_source || list_source ? Tag::Incoming : Tag::Items;
                        if (from == Tag::Items) items();
                        else take(from);
                        // Keep both self-insertion slices distinct from the
                        // ordinary tail shift, even when an offset is zero.
                        if (target == Copy3) {
                            require(count.origin == Origin::Index, "invalid insertion prefix");
                        } else if (frame.self_stage == 1) {
                            require(src.origin == Origin::Constant && !src.bits && dst.origin == Origin::Index &&
                                    count.origin == Origin::Index, "invalid self-insertion prefix");
                            frame.self_stage = 2;
                        } else if (frame.self_stage == 2) {
                            require(src.origin == Origin::AfterGap && dst.origin == Origin::TwiceIndex &&
                                    count.origin == Origin::Tail, "invalid self-insertion suffix");
                            frame.self_stage = 0;
                        } else if (from == Tag::Items) {
                            require(src.origin == Origin::Index && dst.origin == Origin::AfterGap &&
                                    count.origin == Origin::Tail, "invalid insertion shift");
                        }
                        if (!binder) {
                            ArrayMove::Execution{plan.move, nullptr, lists, endpoint(from), endpoint(to),
                                                 result, options, trace}.start(
                                method, ins, src.integer(), dst.integer(), count.integer(), depth,
                                target == Copy3 ? ArrayMove::Prefix : ArrayMove::Copy);
                        }
                    } else if (target == ListCount || target == ListCopy) {
                        const auto destination = target == ListCopy ? take(Tag::Int) : Word{};
                        const bool view = part == ViewCopy || part == ViewCount;
                        if (target == ListCopy) {
                            const auto origin = view ? Origin::Input : list.append() ? Origin::Size : Origin::Index;
                            require(destination.origin == origin, "invalid list copy destination");
                        }
                        const auto offset = destination.integer();
                        if (target == ListCopy) items();
                        require(take(Tag::Collection).bits == (view ? backing() : id), "wrong collection argument");
                        const auto child = !view && source == Kind::ReadOnlyArray
                            ? (target == ListCount ? ViewCount : ViewCopy)
                            : array_backing() ? (target == ListCount ? ArrayCount : ArrayCopy) : target;
                        const auto count = source == Kind::IntEnumerable
                            ? query(target, method, ins, offset) : call(child, method, ins, 0, offset, depth);
                        if (target == ListCount) push(Tag::Int, count, Origin::Added);
                    } else {
                        const auto added = target == Grow ? take(Tag::Int) : Word{};
                        const auto argument = take(Tag::Int);
                        require(target == Capacity ? argument.origin == Origin::CheckedSize :
                                argument.origin == Origin::Index && (list.range() ? added.origin == Origin::Added :
                                added.origin == Origin::Constant && added.bits == 1), "wrong insertion growth input");
                        const auto count = added.integer();
                        const auto input = argument.integer();
                        require(take(Tag::This).bits == receiver, "wrong growth receiver");
                        const auto capacity = call(target, method, ins, input, count, depth);
                        if (target == Capacity) push(Tag::Int, capacity, Origin::NewCapacity);
                    }
                    if (result.status) return 0;
                    break;
                }
                case 0x2a: {
                    const bool returns = part == Capacity || part == ListCount || part == ArrayCount || part == ViewCount;
                    const auto answer = returns ? integer() : 0;
                    require(frame.checked && frame.nonnull && !frame.top, "invalid insertion return");
                    if (part == Grow) require(frame.installed, "incomplete insertion allocation");
                    if (part == Entry)
                        require(frame.empty ? !frame.version_stored && !frame.size_stored :
                                frame.version_stored && frame.size_stored, "incomplete insertion publication");
                    if (!binder) return answer;
                    next = false;
                    returned = true;
                    break;
                }
                default: throw metadata::ParseError{5, 0, "unsupported insertion instruction"};
                }
                if (binder && next) merge(pc);
            }
            require(binder && returned, "missing insertion return");
            return 0;
        }
    };

    Insertion(const Module& core, LinkedListItem& list, const Method& entry, uint32_t owner) {
        Binder binder{core, core.tables, list, *this, owner};
        binder.body(Entry, entry);
        binder.fields();
        if (!list.append()) {
            binder.body(Grow, binder.find(owner, "GrowForInsertion", 0x83, {0x20, 2, 1, 8, 8}));
            binder.body(Capacity, binder.find(owner, "GetNewCapacity", 0x81, {0x20, 1, 8, 8}));
        }
        if (list.range()) {
            binder.collection_methods();
            binder.cursor_methods();
        }
        for (uint8_t i = 0; i < Parts; ++i)
            if (!i || bodies[i].method) binder.bind(static_cast<Part>(i));
        interp::Result result;
        const interp::Options options;
        Execution check{*this, list, &list, &core, nullptr, 0, Kind::IntList, 0, nullptr, result, options, nullptr};
        for (uint8_t i = 0; i < Parts; ++i)
            if (!i || bodies[i].method) check.run(static_cast<Part>(i), 0, 0, 1);
        if (list.range()) check.enumerate(0, 1);
    }

    static bool valid_projection(Kind source, uint32_t id, const Storage& arrays, const Collection& projection) {
        if (!id || !projection.id) return false;
        if (source == Kind::IntEnumerable)
            return projection.backing == source && projection.id == id && projection.snapshot && projection.count >= 0;
        if (source != Kind::ReadOnlyArray || projection.snapshot || projection.count != -1) return false;
        if (id & IntLists::wrapper_tag) return projection.backing == Kind::IntList;
        return projection.backing == Kind::Array && arrays.is_array(projection.id);
    }

    interp::Result execute(const LinkedListItem& list, IntLists& lists, uint32_t receiver, int32_t index,
                           int32_t value, Kind source, uint32_t id, Storage* arrays,
                           const interp::Options& options, Trace* trace, Enumeration* cursor = nullptr,
                           uint32_t depth = 1, const Collection* projection = nullptr) const {
        interp::Result result;
        Execution execution{*this, list, nullptr, nullptr, &lists, receiver, source, id,
                            arrays, result, options, trace, cursor, projection};
        if (trace && depth == 1) trace->used = 0;
        try {
            lists.items(receiver);
            if ((arrays != nullptr) != list.range()) {
                execution.fail(3, list.target(), 0, "wrong insertion entry");
            } else if (projection && (!arrays || cursor || !valid_projection(source, id, *arrays, *projection))) {
                execution.fail(3, list.target(), 0, "invalid list collection projection");
            } else if (cursor && (!list.range() || (source != Kind::Object && source != Kind::IntEnumerable) ||
                                  !id || !cursor->invoke ||
                                  !cursor->raise || (trace && !cursor->flush) || cursor->active ||
                                  cursor->remaining != options.budget)) {
                execution.fail(3, list.target(), 0, "invalid list enumerator input");
            } else if (!cursor && !projection && list.range() && source != Kind::IntList &&
                       !(source == Kind::Array && (!id || arrays->is_array(id))) &&
                       !(!id && (source == Kind::Null || source == Kind::IntEnumerable))) {
                execution.fail(5, list.target(), 0, "unsupported insertion collection");
            } else if (depth > options.max_depth) {
                execution.fail(7, list.target(), 0, "insertion call depth");
            } else {
                if (list.range() && id && source == Kind::IntList) lists.items(id);
                if (projection && projection->backing == Kind::IntList) lists.items(projection->id);
                if (options.on_enter) options.on_enter(options.user, list.target(), depth);
                execution.run(Entry, static_cast<uint32_t>(index), static_cast<uint32_t>(value), depth);
            }
        } catch (const StorageError& error) {
            execution.fail(error.status, list.target(), 0, error.reason);
        }
        return result;
    }
};

interp::Result LinkedListItem::execute_range(IntLists& lists, uint32_t receiver, int32_t index,
                                             Kind source, uint32_t id, Storage& arrays,
                                             const interp::Options& options, Trace* trace, Enumeration* cursor,
                                             const Collection* projection) const {
    if (!range()) {
        interp::Result result;
        result.status = 3;
        result.image = &image();
        result.method = &target();
        result.reason = "wrong list range entry";
        return result;
    }
    return insertion_->execute(*this, lists, receiver, index, 0, source, id, &arrays,
                               options, trace, cursor, 1, projection);
}
