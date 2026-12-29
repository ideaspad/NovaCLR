// Included in novaclr::vm by managed_calls.cpp. Authenticates original .NET 10
// System.Private.CoreLib System.WeakReference and System.WeakReference<T> IL
// graphs before admission. Any identity, metadata, or IL mismatch fails closed.
namespace {
namespace weak_ref_binding {

using pair_binding::Pattern;
using pair_binding::require;
using Graph = typed::LinkedWeakReference;
using Edge = Graph::Edge;
using typed::Kind;
using typed::Type;
constexpr uint32_t mask = 0xffffffu;

enum class Slot : uint8_t {
    This, Object, Target, Int, IntPtr, OutTarget, ComInfo, ComAware, LocalAddr, Text, Exception, FnPtr, Null
};

inline bool ref_slot(Slot s) {
    return s == Slot::Object || s == Slot::Target || s == Slot::ComInfo ||
           s == Slot::ComAware || s == Slot::Text || s == Slot::Exception;
}

struct FrameSpec {
    std::vector<Slot> args;
    std::vector<Slot> locals;
    bool has_result = false;
    Slot result = Slot::Int;
    bool is_ctor = false;
    bool is_create = false;
    bool is_internal_get = false;
    bool is_sr_getter = false;
    bool is_generic = false;
};

struct State {
    std::vector<Slot> stack;
    bool reached = false;
    bool stored_handle = false;

    void take(Slot kind) {
        require(!stack.empty() && (stack.back() == kind || (stack.back() == Slot::Null && ref_slot(kind))),
                "invalid weak reference stack operand");
        stack.pop_back();
    }

    void merge(const State& incoming) {
        if (!reached) {
            *this = incoming;
            return;
        }
        require(stack.size() == incoming.stack.size() && stored_handle == incoming.stored_handle,
                "inconsistent weak reference control flow");
        for (size_t i = 0; i < stack.size(); ++i) {
            if (stack[i] == incoming.stack[i]) continue;
            if (stack[i] == Slot::Null && ref_slot(incoming.stack[i])) stack[i] = incoming.stack[i];
            else if (incoming.stack[i] == Slot::Null && ref_slot(stack[i])) continue;
            else require(false, "inconsistent weak reference control flow");
        }
    }
};

struct Binder : pair_binding::Definitions {
    Graph& graph;
    const metadata::AssemblyCatalog& catalog;
    uint32_t weak_type = 0;
    uint32_t weak_generic = 0;
    uint32_t object_type = 0;
    uint32_t gc_type = 0;
    uint32_t gc_handle_type = 0;
    uint32_t gc_handle_enum = 0;
    uint32_t com_aware = 0;
    uint32_t com_info = 0;
    uint32_t com_object = 0;
    uint32_t sr_type = 0;
    uint32_t invalid_op_type = 0;
    uint32_t unsafe_type = 0;
    uint32_t weak_field_rid = 0;
    uint32_t weak_generic_field_rid = 0;
    uint32_t com_callback_field_rid = 0;
    std::map<uint32_t, uint32_t> body_index{};
    std::map<uint32_t, uint32_t> service_index{};

    uint32_t resolve_core_type(std::string_view name) const {
        const auto found = catalog.resolve(core_identity, name);
        require(found.module == core.index && found.type_rid && found.type_rid <= tables.count(2),
                "missing CoreLib weak reference dependency type");
        return 0x02000000u | found.type_rid;
    }

    const Method& internal_call(uint32_t type, std::string_view name, const Pattern& signature,
                                uint32_t flags) const {
        const Method* found = nullptr;
        const auto rid = type & mask;
        for (auto i = core.first(rid); i < core.first(rid + 1); ++i) {
            const auto& candidate = core.image.methods.at(i - 1);
            if (candidate.name != name || !match(tables.blob(tables.get(6, i, 4)), signature)) continue;
            require(!found && candidate.token == (0x06000000u | i) && candidate.flags == flags &&
                    candidate.impl_flags == 0x1000u && !candidate.rva && !candidate.il_size &&
                    core.view().owners.at(candidate.token) == type,
                    "invalid weak reference InternalCall target");
            found = &candidate;
        }
        require(found != nullptr, "missing weak reference InternalCall target");
        return *found;
    }

    uint32_t register_service(const Method& m) {
        const auto found = service_index.find(m.token);
        if (found != service_index.end()) return found->second;
        const auto idx = static_cast<uint32_t>(graph.services.size());
        graph.services.push_back(&m);
        service_index.emplace(m.token, idx);
        return idx;
    }

    bool has_intrinsic_attribute(uint32_t method_token) const {
        const uint32_t parent = ((method_token & mask) << 5) | 0u;
        for (uint32_t i = 1; i <= tables.count(12); ++i) {
            if (tables.get(12, i, 0) != parent) continue;
            const auto ctor = tables.get(12, i, 1);
            if ((ctor & 7u) != 2u) continue;
            const auto row = ctor >> 3;
            if (!row || row > core.image.methods.size()) continue;
            const auto& attr = core.image.methods[row - 1];
            if (attr.type == "System.Runtime.CompilerServices.IntrinsicAttribute" && attr.name == ".ctor")
                return true;
        }
        return false;
    }

    void check_enum_literal(uint32_t field_rid, int32_t expected) const {
        const auto parent = (field_rid << 2) | 0u;
        uint32_t low = 1, high = tables.count(11) + 1;
        while (low < high) {
            const auto mid = low + (high - low) / 2;
            if (tables.get(11, mid, 1) < parent) low = mid + 1;
            else high = mid;
        }
        require(low <= tables.count(11) && tables.get(11, low, 1) == parent &&
                tables.get(11, low, 0) == 8u, "missing GCHandleType literal constant");
        const auto blob = tables.blob(tables.get(11, low, 2));
        require(blob.size == 4, "invalid GCHandleType literal size");
        const auto* bytes = core.image.bytes.data() + blob.offset;
        const uint32_t actual = static_cast<uint32_t>(bytes[0]) |
                                (static_cast<uint32_t>(bytes[1]) << 8) |
                                (static_cast<uint32_t>(bytes[2]) << 16) |
                                (static_cast<uint32_t>(bytes[3]) << 24);
        require(actual == static_cast<uint32_t>(expected), "wrong GCHandleType literal value");
    }

    void check_types() {
        object_type = resolve_core_type("System.Object");
        weak_type = resolve_core_type("System.WeakReference");
        weak_generic = resolve_core_type("System.WeakReference`1");
        gc_type = resolve_core_type("System.GC");
        gc_handle_type = resolve_core_type("System.Runtime.InteropServices.GCHandle");
        gc_handle_enum = resolve_core_type("System.Runtime.InteropServices.GCHandleType");
        com_aware = resolve_core_type("System.ComAwareWeakReference");
        com_object = resolve_core_type("System.__ComObject");
        sr_type = resolve_core_type("System.SR");
        invalid_op_type = resolve_core_type("System.InvalidOperationException");
        unsafe_type = resolve_core_type("System.Runtime.CompilerServices.Unsafe");

        // Locate nested ComInfo inside System.ComAwareWeakReference.
        for (uint32_t i = 1; i <= tables.count(41); ++i) {
            if (tables.get(41, i, 1) != (com_aware & mask)) continue;
            const auto nested = tables.get(41, i, 0);
            if (!nested || nested > tables.count(2)) continue;
            if (tables.string(tables.get(2, nested, 1)) == "ComInfo" && !tables.get(2, nested, 2)) {
                require(!com_info, "duplicate ComInfo type");
                com_info = 0x02000000u | nested;
            }
        }
        require(com_info != 0 && tables.get(2, com_info & mask, 0) == 0x100105u, "invalid ComInfo type");

        // Verify System.WeakReference layout and _taggedHandle field.
        const auto wr_rid = weak_type & mask;
        require(tables.get(2, wr_rid, 0) == 0x102001u &&
                tables.get(2, wr_rid, 3) == ((object_type & mask) << 2) &&
                !core.signatures().type_arity(weak_type),
                "invalid System.WeakReference definition");
        weak_field_rid = field(weak_type, "_taggedHandle", {6, 0x18}, 0x1u);
        {
            const auto first = tables.get(2, wr_rid, 4);
            const auto end = wr_rid == tables.count(2) ? tables.count(4) + 1 : tables.get(2, wr_rid + 1, 4);
            uint32_t instance_fields = 0;
            for (auto i = first; i < end; ++i)
                if (!(tables.get(4, i, 0) & 0x10u)) ++instance_fields;
            require(instance_fields == 1, "unexpected System.WeakReference instance fields");
        }

        // Verify System.WeakReference`1 layout, where T : class constraint, and _taggedHandle field.
        const auto wr1_rid = weak_generic & mask;
        require(tables.get(2, wr1_rid, 0) == 0x102101u &&
                tables.get(2, wr1_rid, 3) == ((object_type & mask) << 2) &&
                core.signatures().type_arity(weak_generic) == 1u,
                "invalid System.WeakReference`1 definition");
        {
            uint32_t gp = 0;
            for (uint32_t i = 1; i <= tables.count(42); ++i) {
                if (tables.get(42, i, 2) != ((wr1_rid << 1) | 0u)) continue;
                require(!gp && tables.get(42, i, 0) == 0u && tables.get(42, i, 1) == 0x4u,
                        "invalid System.WeakReference`1 generic constraint");
                gp = i;
            }
            require(gp != 0, "missing System.WeakReference`1 generic parameter");
            for (uint32_t i = 1; i <= tables.count(44); ++i)
                require(tables.get(44, i, 0) != gp, "unexpected System.WeakReference`1 interface constraint");
        }
        weak_generic_field_rid = field(weak_generic, "_taggedHandle", {6, 0x18}, 0x1u);
        {
            const auto first = tables.get(2, wr1_rid, 4);
            const auto end = wr1_rid == tables.count(2) ? tables.count(4) + 1 : tables.get(2, wr1_rid + 1, 4);
            uint32_t instance_fields = 0;
            for (auto i = first; i < end; ++i)
                if (!(tables.get(4, i, 0) & 0x10u)) ++instance_fields;
            require(instance_fields == 1, "unexpected System.WeakReference`1 instance fields");
        }

        // Verify GCHandleType.Weak == 0 and GCHandleType.WeakTrackResurrection == 1.
        const auto weak_enum_rid = field(gc_handle_enum, "Weak", {6, 0x11, gc_handle_enum}, 0x8056u);
        const auto track_enum_rid = field(gc_handle_enum, "WeakTrackResurrection", {6, 0x11, gc_handle_enum}, 0x8056u);
        check_enum_literal(weak_enum_rid, 0);
        check_enum_literal(track_enum_rid, 1);

        // Verify System.ComAwareWeakReference::s_possiblyComObjectCallback static fnptr field.
        com_callback_field_rid = field(com_aware, "s_possiblyComObjectCallback",
                                       {6, 0x1b, 0, 1, 2, 0x1c}, 0x11u);
    }

    Pattern weak_generic_parent() const {
        return {0x15, 0x12, weak_generic, 1, 0x13, 0};
    }

    void check_locals(const Method& m, const Pattern& expected) const {
        if (expected.empty()) {
            require(!m.local_count && !m.local_signature, "unexpected weak reference locals");
            return;
        }
        const auto row = m.local_signature & mask;
        require(m.local_signature >> 24 == 17u && row && row <= tables.count(17) &&
                match(tables.blob(tables.get(17, row, 0)), expected),
                "invalid weak reference local signature");
    }

    bool is_tagged_field(uint32_t operand, bool generic) const {
        if (!generic) return operand == (0x04000000u | weak_field_rid);
        if (operand >> 24 != 10u) return false;
        const auto rid = operand & mask;
        if (!rid || rid > tables.count(10)) return false;
        const auto parent = tables.get(10, rid, 0);
        return (parent & 7u) == 4u && spec(parent >> 3, weak_generic_parent()) &&
               tables.string(tables.get(10, rid, 1)) == "_taggedHandle" &&
               match(tables.blob(tables.get(10, rid, 2)), {6, 0x18});
    }

    bool is_var0_spec(uint32_t operand) const {
        return operand >> 24 == 27u && spec(operand & mask, {0x13, 0});
    }

    const Method& resolve_member_in_core(uint32_t operand, uint32_t expected_owner,
                                         std::string_view expected_name, const Pattern& sig,
                                         uint32_t flags, uint32_t impl = 0) const {
        if (operand >> 24 == 6u) {
            const auto& m = method(expected_owner, expected_name, sig, flags, impl);
            require(m.token == operand, "wrong CoreLib weak reference MethodDef operand");
            return m;
        }
        require(expected_owner == weak_generic && operand >> 24 == 10u,
                "invalid CoreLib weak reference call operand");
        member(operand, weak_generic_parent(), expected_name, sig);
        return method(expected_owner, expected_name, sig, flags, impl);
    }

    uint32_t bind_body(const Method& m, const FrameSpec& spec_in, const Pattern& local_sig) {
        const auto found = body_index.find(m.token);
        if (found != body_index.end()) return found->second;
        require(graph.bodies.size() < 24 && m.il_size && m.il_size <= 256 &&
                !m.has_sections && m.max_stack <= 8 && !core.needs_init(m),
                "invalid weak reference CoreLib method body");
        check_locals(m, local_sig);

        const auto idx = static_cast<uint32_t>(graph.bodies.size());
        body_index.emplace(m.token, idx);
        graph.bodies.emplace_back();
        {
            auto& b = graph.bodies[idx];
            b.fn.origin = &core.image;
            b.fn.method = &m;
            b.fn.owner = core.view().owners.at(m.token);
            b.local_count = static_cast<uint32_t>(spec_in.locals.size());
            b.returns_value = spec_in.has_result;
            b.returns_intptr = spec_in.has_result && spec_in.result == Slot::IntPtr;
            typed::decode(core.view(), b.fn);
            require(!b.fn.code.empty(), "empty weak reference IL body");
            b.edges.assign(b.fn.code.size(), Edge::None);
            b.targets.assign(b.fn.code.size(), 0);
            graph.bytes += m.il_size;
        }

        // Verify every single instruction and branch target with forward dataflow.
        const size_t n_ins = graph.bodies[idx].fn.code.size();
        std::vector<State> flow(n_ins);
        flow.front().reached = true;
        bool saw_return = false;
        bool saw_throw = false;
        bool saw_ldind_ref = false;

        for (size_t pc = 0; pc < n_ins; ++pc) {
            // Re-index each iteration in case recursive bind_body grows graph.bodies.
            const auto ins = graph.bodies[idx].fn.code[pc];
            auto state = flow[pc];
            require(state.reached && !ins.constraint && !ins.tail && !ins.read_only &&
                    !ins.is_volatile && !ins.alignment,
                    "invalid weak reference instruction or prefix");

            Edge edge = Edge::None;
            uint32_t target_id = 0;
            bool fallthrough = true;

            switch (ins.op) {
            case 0x00: break;
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: {
                const uint32_t arg = ins.op == 0x0e ? ins.operand : (ins.op - 0x02u);
                require(arg < spec_in.args.size(), "weak reference argument out of range");
                state.stack.push_back(spec_in.args[arg]);
                break;
            }
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: {
                const uint32_t loc = ins.op == 0x11 ? ins.operand : (ins.op - 0x06u);
                require(loc < spec_in.locals.size(), "weak reference local read out of range");
                state.stack.push_back(spec_in.locals[loc]);
                break;
            }
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: {
                const uint32_t loc = ins.op == 0x13 ? ins.operand : (ins.op - 0x0au);
                require(loc < spec_in.locals.size(), "weak reference local write out of range");
                state.take(spec_in.locals[loc]);
                break;
            }
            case 0x12: {
                require(spec_in.is_generic && ins.operand < spec_in.locals.size() &&
                        spec_in.locals[ins.operand] == Slot::Target,
                        "invalid weak reference ldloca.s");
                state.stack.push_back(Slot::LocalAddr);
                break;
            }
            case 0x14: {
                state.stack.push_back(Slot::Null);
                break;
            }
            case 0x16: case 0x17: case 0x18: case 0x19: {
                state.stack.push_back(Slot::Int);
                break;
            }
            case 0x25: {
                require(!state.stack.empty(), "weak reference dup underflow");
                state.stack.push_back(state.stack.back());
                break;
            }
            case 0x26: {
                require(!state.stack.empty(), "weak reference pop underflow");
                state.stack.pop_back();
                break;
            }
            case 0xd3: case 0xe0: {
                state.take(Slot::Int);
                state.stack.push_back(Slot::IntPtr);
                break;
            }
            case 0x66: {
                state.take(Slot::IntPtr);
                state.stack.push_back(Slot::IntPtr);
                break;
            }
            case 0x5f: case 0x60: {
                state.take(Slot::IntPtr);
                state.take(Slot::IntPtr);
                state.stack.push_back(Slot::IntPtr);
                break;
            }
            case 0xfe03: {
                require(state.stack.size() >= 2, "weak reference cgt.un underflow");
                const auto rhs = state.stack.back();
                const auto lhs = state.stack[state.stack.size() - 2];
                require((lhs == Slot::IntPtr && rhs == Slot::IntPtr) ||
                        ((lhs == Slot::Object || lhs == Slot::Null) && (rhs == Slot::Object || rhs == Slot::Null)),
                        "invalid weak reference cgt.un operands");
                state.stack.pop_back();
                state.stack.pop_back();
                state.stack.push_back(Slot::Int);
                break;
            }
            case 0x2b: case 0x38: {
                require(ins.target > pc && ins.target < n_ins, "invalid weak reference branch");
                flow[ins.target].merge(state);
                fallthrough = false;
                break;
            }
            case 0x2c: case 0x2d: case 0x39: case 0x3a: {
                require(!state.stack.empty(), "weak reference branch underflow");
                const auto cond = state.stack.back();
                require(cond == Slot::Int || cond == Slot::IntPtr ||
                        cond == Slot::Object || cond == Slot::ComInfo || cond == Slot::Null,
                        "invalid weak reference branch operand");
                state.stack.pop_back();
                require(ins.target > pc && ins.target < n_ins, "invalid weak reference conditional branch");
                flow[ins.target].merge(state);
                break;
            }
            case 0x33: case 0x40: {
                require(state.stack.size() >= 2, "weak reference bne.un underflow");
                const auto rhs = state.stack.back();
                const auto lhs = state.stack[state.stack.size() - 2];
                require((lhs == Slot::FnPtr && rhs == Slot::IntPtr) ||
                        (lhs == Slot::IntPtr && rhs == Slot::IntPtr),
                        "invalid weak reference bne.un operands");
                state.stack.pop_back();
                state.stack.pop_back();
                require(ins.target > pc && ins.target < n_ins, "invalid weak reference bne.un target");
                flow[ins.target].merge(state);
                break;
            }
            case 0x50: {
                require(spec_in.is_internal_get && !saw_ldind_ref, "unexpected ldind.ref in weak reference graph");
                state.take(Slot::IntPtr);
                state.stack.push_back(Slot::Object);
                edge = Edge::ServiceGetRef;
                saw_ldind_ref = true;
                break;
            }
            case 0x72: {
                require(spec_in.is_sr_getter && graph.resource_key.empty(), "unexpected ldstr in weak reference graph");
                graph.resource_key = metadata::UserStringHeap(core.pe).read(
                    ins.operand, m.il_offset + ins.il + 1, 256);
                require(!graph.resource_key.empty(), "empty weak reference resource key");
                graph.bytes += graph.resource_key.size() * sizeof(char16_t);
                state.stack.push_back(Slot::Text);
                edge = Edge::ResourceKey;
                break;
            }
            case 0x75: {
                require(ins.operand == com_object, "unexpected isinst target in weak reference graph");
                state.take(Slot::Object);
                state.stack.push_back(Slot::Object);
                edge = Edge::IsInstComObject;
                break;
            }
            case 0x7b: {
                require(is_tagged_field(ins.operand, spec_in.is_generic), "unexpected ldfld in weak reference graph");
                state.take(Slot::This);
                state.stack.push_back(Slot::IntPtr);
                edge = Edge::FieldTaggedHandle;
                break;
            }
            case 0x7c: {
                require(is_tagged_field(ins.operand, spec_in.is_generic), "unexpected ldflda in weak reference graph");
                state.take(Slot::This);
                state.stack.push_back(Slot::LocalAddr);
                edge = Edge::UnsupportedBranch;
                break;
            }
            case 0x7d: {
                require(spec_in.is_create && !state.stored_handle &&
                        is_tagged_field(ins.operand, spec_in.is_generic),
                        "unexpected stfld in weak reference graph");
                state.take(Slot::IntPtr);
                state.take(Slot::This);
                state.stored_handle = true;
                edge = Edge::FieldTaggedHandle;
                break;
            }
            case 0x7e: {
                require(ins.operand == (0x04000000u | com_callback_field_rid),
                        "unexpected ldsfld in weak reference graph");
                state.stack.push_back(Slot::FnPtr);
                edge = Edge::FieldComCallback;
                break;
            }
            case 0x81: {
                require(spec_in.is_generic && is_var0_spec(ins.operand), "unexpected stobj in weak reference graph");
                state.take(Slot::Target);
                state.take(Slot::OutTarget);
                edge = Edge::StoreTarget;
                break;
            }
            case 0x8c: {
                require(spec_in.is_generic && is_var0_spec(ins.operand), "unexpected box in weak reference graph");
                state.take(Slot::Target);
                state.stack.push_back(Slot::Object);
                edge = Edge::BoxTarget;
                break;
            }
            case 0xfe15: {
                require(spec_in.is_generic && is_var0_spec(ins.operand), "unexpected initobj in weak reference graph");
                state.take(Slot::LocalAddr);
                edge = Edge::InitTarget;
                break;
            }
            case 0x29: {
                const auto row = ins.operand & mask;
                require(ins.operand >> 24 == 17u && row && row <= tables.count(17) &&
                        match(tables.blob(tables.get(17, row, 0)), {0, 1, 2, 0x1c}),
                        "invalid weak reference calli signature");
                state.take(Slot::FnPtr);
                state.take(Slot::Object);
                state.stack.push_back(Slot::Int);
                edge = Edge::UnsupportedBranch;
                break;
            }
            case 0x73: {
                const auto& ctor = method(invalid_op_type, ".ctor", {0x20, 1, 1, 0x0e}, 0x1886u);
                require(ins.operand == ctor.token, "unexpected newobj in weak reference graph");
                state.take(Slot::Text);
                state.stack.push_back(Slot::Exception);
                edge = Edge::ServiceExceptionCtor;
                target_id = register_service(ctor);
                break;
            }
            case 0x7a: {
                state.take(Slot::Exception);
                require(state.stack.empty(), "non-empty stack at weak reference throw");
                saw_throw = true;
                fallthrough = false;
                break;
            }
            case 0x6f: {
                if (ins.operand >> 24 == 6u) {
                    const auto row = ins.operand & mask;
                    require(row && row <= core.image.methods.size(), "invalid weak reference callvirt token");
                    const auto& callee = core.image.methods[row - 1];
                    if (callee.name == "get_WeakHandle") {
                        const auto& check_m = method(com_aware, "get_WeakHandle", {0x20, 0, 0x18}, 0x883u);
                        require(callee.token == check_m.token, "invalid ComAwareWeakReference.get_WeakHandle");
                        state.take(Slot::ComAware);
                        state.stack.push_back(Slot::IntPtr);
                        edge = Edge::UnsupportedBranch;
                        break;
                    }
                    if (callee.name == "get_Target") {
                        const auto& check_m = method(com_aware, "get_Target", {0x20, 0, 0x1c}, 0x883u);
                        require(callee.token == check_m.token, "invalid ComAwareWeakReference.get_Target");
                        state.take(Slot::ComAware);
                        state.stack.push_back(Slot::Object);
                        edge = Edge::UnsupportedBranch;
                        break;
                    }
                    require(false, "unsupported callvirt in weak reference graph");
                }
                require(ins.operand >> 24 == 43u, "invalid generic callvirt in weak reference graph");
                const auto row = ins.operand & mask;
                require(row && row <= tables.count(43), "invalid MethodSpec in weak reference graph");
                const auto def = tables.get(43, row, 0);
                require((def & 1u) == 0u, "expected MethodDef in weak reference MethodSpec");
                const auto& rehydrate = method(com_aware, "RehydrateTarget", {0x30, 1, 0, 0x1e, 0}, 0x83u);
                require((def >> 1) == (rehydrate.token & mask), "unexpected generic callvirt in weak reference graph");
                const Pattern expected_spec = spec_in.is_generic ? Pattern{0x0a, 1, 0x13, 0} : Pattern{0x0a, 1, 0x1c};
                require(match(tables.blob(tables.get(43, row, 1)), expected_spec),
                        "invalid RehydrateTarget instantiation");
                state.take(Slot::ComAware);
                state.stack.push_back(spec_in.is_generic ? Slot::Target : Slot::Object);
                edge = Edge::UnsupportedBranch;
                break;
            }
            case 0x28: {
                bind_call_edge(ins.operand, spec_in, state, edge, target_id);
                break;
            }
            case 0x2a: {
                if (spec_in.has_result) state.take(spec_in.result);
                if (spec_in.is_create) require(state.stored_handle, "Create returned without storing _taggedHandle");
                require(state.stack.empty(), "non-empty stack at weak reference return");
                saw_return = true;
                fallthrough = false;
                break;
            }
            default:
                require(false, "unsupported opcode in weak reference CoreLib IL");
            }

            graph.bodies[idx].edges[pc] = edge;
            graph.bodies[idx].targets[pc] = target_id;

            if (fallthrough) {
                require(pc + 1 < n_ins && state.stack.size() <= m.max_stack,
                        "weak reference IL fallthrough or stack overflow");
                flow[pc + 1].merge(state);
            }
        }
        require(saw_return || saw_throw, "weak reference body has no exit");
        if (spec_in.is_internal_get) require(saw_ldind_ref, "GCHandle.InternalGet missing ldind.ref");
        return idx;
    }

    void bind_call_edge(uint32_t operand, const FrameSpec& caller, State& state,
                        Edge& edge, uint32_t& target_id) {
        if (operand >> 24 == 43u) {
            const auto row = operand & mask;
            require(caller.is_generic && row && row <= tables.count(43),
                    "unexpected MethodSpec call in weak reference graph");
            const auto def = tables.get(43, row, 0);
            require((def & 1u) == 0u, "expected MethodDef for Unsafe.As");
            const auto& as_m = method(unsafe_type, "As", {0x10, 1, 1, 0x1e, 0, 0x1c}, 0x96u, 0x100u);
            require((def >> 1) == (as_m.token & mask) && has_intrinsic_attribute(as_m.token) &&
                    match(tables.blob(tables.get(43, row, 1)), {0x0a, 1, 0x13, 0}),
                    "invalid Unsafe.As instantiation in weak reference graph");
            state.take(Slot::Object);
            state.stack.push_back(Slot::Target);
            edge = Edge::ServiceUnsafeAs;
            target_id = register_service(as_m);
            return;
        }
        if (operand >> 24 == 10u) {
            require(caller.is_generic, "unexpected MemberRef call in non-generic weak reference body");
            const auto rid = operand & mask;
            require(rid && rid <= tables.count(10), "invalid MemberRef in WeakReference`1 body");
            const auto name = tables.string(tables.get(10, rid, 1));
            if (name == ".ctor") {
                const auto& callee = resolve_member_in_core(
                    operand, weak_generic, ".ctor", {0x20, 2, 1, 0x13, 0, 2}, 0x1886u);
                state.take(Slot::Int);
                state.take(Slot::Target);
                state.take(Slot::This);
                FrameSpec next{{Slot::This, Slot::Target, Slot::Int}, {}, false, Slot::Int,
                               true, false, false, false, true};
                edge = Edge::CallBody;
                target_id = bind_body(callee, next, {});
                return;
            }
            if (name == "Create") {
                const auto& callee = resolve_member_in_core(
                    operand, weak_generic, "Create", {0x20, 2, 1, 0x13, 0, 2}, 0x81u);
                state.take(Slot::Int);
                state.take(Slot::Target);
                state.take(Slot::This);
                FrameSpec next{{Slot::This, Slot::Target, Slot::Int}, {Slot::IntPtr, Slot::ComInfo},
                               false, Slot::Int, false, true, false, false, true};
                edge = Edge::CallBody;
                target_id = bind_body(callee, next, {7, 2, 0x18, 0x12, com_info});
                return;
            }
            if (name == "get_Target") {
                const auto& callee = resolve_member_in_core(
                    operand, weak_generic, "get_Target", {0x20, 0, 0x13, 0}, 0x881u, 0x100u);
                state.take(Slot::This);
                state.stack.push_back(Slot::Target);
                FrameSpec next{{Slot::This}, {Slot::IntPtr, Slot::Target, Slot::ComAware},
                               true, Slot::Target, false, false, false, false, true};
                edge = Edge::CallBody;
                target_id = bind_body(callee, next, {7, 3, 0x18, 0x13, 0, 0x12, com_aware});
                return;
            }
            require(false, "unsupported MemberRef call in WeakReference`1 body");
        }

        require(operand >> 24 == 6u, "invalid call token in weak reference graph");
        const auto row = operand & mask;
        require(row && row <= core.image.methods.size(), "weak reference call token out of range");
        const auto& callee = core.image.methods[row - 1];
        const auto owner = core.view().owners.at(callee.token);

        if (owner == object_type && callee.name == ".ctor") {
            const auto& m = method(object_type, ".ctor", {0x20, 0, 1}, 0x1886u);
            require(m.token == callee.token && caller.is_ctor, "invalid Object..ctor call");
            state.take(Slot::This);
            FrameSpec next{{Slot::This}, {}, false, Slot::Int, false, false, false, false, false};
            edge = Edge::CallBody;
            target_id = bind_body(m, next, {});
            return;
        }
        if (owner == gc_type && callee.name == "KeepAlive") {
            const auto& m = method(gc_type, "KeepAlive", {0, 1, 1, 0x1c}, 0x96u, 0x8u);
            require(m.token == callee.token, "invalid GC.KeepAlive call");
            state.take(Slot::This);
            FrameSpec next{{Slot::Object}, {}, false, Slot::Int, false, false, false, false, false};
            edge = Edge::CallBody;
            target_id = bind_body(m, next, {});
            return;
        }
        if (owner == weak_type && callee.name == ".ctor") {
            const auto& m = method(weak_type, ".ctor", {0x20, 2, 1, 0x1c, 2}, 0x1886u);
            require(m.token == callee.token && !caller.is_generic, "invalid WeakReference..ctor call");
            state.take(Slot::Int);
            state.take(Slot::Object);
            state.take(Slot::This);
            FrameSpec next{{Slot::This, Slot::Object, Slot::Int}, {}, false, Slot::Int,
                           true, false, false, false, false};
            edge = Edge::CallBody;
            target_id = bind_body(m, next, {});
            return;
        }
        if (owner == weak_type && callee.name == "Create") {
            const auto& m = method(weak_type, "Create", {0x20, 2, 1, 0x1c, 2}, 0x81u);
            require(m.token == callee.token && !caller.is_generic, "invalid WeakReference.Create call");
            state.take(Slot::Int);
            state.take(Slot::Object);
            state.take(Slot::This);
            FrameSpec next{{Slot::This, Slot::Object, Slot::Int}, {Slot::IntPtr, Slot::ComInfo},
                           false, Slot::Int, false, true, false, false, false};
            edge = Edge::CallBody;
            target_id = bind_body(m, next, {7, 2, 0x18, 0x12, com_info});
            return;
        }
        if (owner == weak_type && callee.name == "IsTrackResurrection") {
            const auto& m = method(weak_type, "IsTrackResurrection", {0x20, 0, 2}, 0x81u);
            require(m.token == callee.token && !caller.is_generic, "invalid IsTrackResurrection call");
            state.take(Slot::This);
            state.stack.push_back(Slot::Int);
            FrameSpec next{{Slot::This}, {}, true, Slot::Int, false, false, false, false, false};
            edge = Edge::CallBody;
            target_id = bind_body(m, next, {});
            return;
        }
        if (owner == weak_type && callee.name == "get_WeakHandle") {
            const auto& m = method(weak_type, "get_WeakHandle", {0x20, 0, 0x18}, 0x883u, 0x100u);
            require(m.token == callee.token && !caller.is_generic, "invalid get_WeakHandle call");
            state.take(Slot::This);
            state.stack.push_back(Slot::IntPtr);
            FrameSpec next{{Slot::This}, {Slot::IntPtr}, true, Slot::IntPtr, false, false, false, false, false};
            edge = Edge::CallBody;
            target_id = bind_body(m, next, {7, 1, 0x18});
            return;
        }
        if (owner == gc_handle_type && callee.name == "InternalAlloc") {
            const auto& m = method(gc_handle_type, "InternalAlloc", {0, 2, 0x18, 0x1c, 0x11, gc_handle_enum}, 0x93u);
            require(m.token == callee.token && caller.is_create, "invalid GCHandle.InternalAlloc call");
            state.take(Slot::Int);
            state.take(Slot::Object);
            state.stack.push_back(Slot::IntPtr);
            FrameSpec next{{Slot::Object, Slot::Int}, {Slot::IntPtr}, true, Slot::IntPtr,
                           false, false, false, false, false};
            edge = Edge::CallBody;
            target_id = bind_body(m, next, {7, 1, 0x18});
            return;
        }
        if (owner == gc_handle_type && callee.name == "_InternalAlloc") {
            const auto& m = internal_call(gc_handle_type, "_InternalAlloc",
                                          {0, 2, 0x18, 0x1c, 0x11, gc_handle_enum}, 0x91u);
            require(m.token == callee.token, "invalid GCHandle._InternalAlloc call");
            state.take(Slot::Int);
            state.take(Slot::Object);
            state.stack.push_back(Slot::IntPtr);
            edge = Edge::ServiceAlloc;
            target_id = register_service(m);
            return;
        }
        if (owner == gc_handle_type && callee.name == "InternalAllocWithGCTransition") {
            const auto& m = method(gc_handle_type, "InternalAllocWithGCTransition",
                                   {0, 2, 0x18, 0x1c, 0x11, gc_handle_enum}, 0x91u, 0x8u);
            require(m.token == callee.token, "invalid GCHandle.InternalAllocWithGCTransition call");
            state.take(Slot::Int);
            state.take(Slot::Object);
            state.stack.push_back(Slot::IntPtr);
            edge = Edge::UnsupportedBranch;
            return;
        }
        if (owner == gc_handle_type && callee.name == "InternalGet") {
            const auto& m = method(gc_handle_type, "InternalGet", {0, 1, 0x1c, 0x18}, 0x93u);
            require(m.token == callee.token, "invalid GCHandle.InternalGet call");
            state.take(Slot::IntPtr);
            state.stack.push_back(Slot::Object);
            FrameSpec next{{Slot::IntPtr}, {}, true, Slot::Object, false, false, true, false, false};
            edge = Edge::CallBody;
            target_id = bind_body(m, next, {});
            return;
        }
        if (owner == gc_handle_type && callee.name == "InternalSet") {
            const auto& m = internal_call(gc_handle_type, "InternalSet", {0, 2, 1, 0x18, 0x1c}, 0x93u);
            require(m.token == callee.token, "invalid GCHandle.InternalSet call");
            state.take(Slot::Object);
            state.take(Slot::IntPtr);
            edge = Edge::ServiceSet;
            target_id = register_service(m);
            return;
        }
        if (owner == com_info && callee.name == "FromObject") {
            const auto& m = method(com_info, "FromObject", {0, 1, 0x12, com_info, 0x1c}, 0x93u, 0x100u);
            require(m.token == callee.token, "invalid ComInfo.FromObject call");
            state.take(Slot::Object);
            state.stack.push_back(Slot::ComInfo);
            FrameSpec next{{Slot::Object}, {}, true, Slot::ComInfo, false, false, false, false, false};
            edge = Edge::CallBody;
            target_id = bind_body(m, next, {});
            return;
        }
        if (owner == com_info && callee.name == "FromObjectSlow") {
            const auto& m = method(com_info, "FromObjectSlow", {0, 1, 0x12, com_info, 0x1c}, 0x91u, 0x8u);
            require(m.token == callee.token, "invalid ComInfo.FromObjectSlow call");
            state.take(Slot::Object);
            state.stack.push_back(Slot::ComInfo);
            edge = Edge::UnsupportedBranch;
            return;
        }
        if (owner == com_aware && callee.name == "PossiblyComObject") {
            const auto& m = method(com_aware, "PossiblyComObject", {0, 1, 2, 0x1c}, 0x93u, 0x100u);
            require(m.token == callee.token, "invalid ComAwareWeakReference.PossiblyComObject call");
            state.take(Slot::Object);
            state.stack.push_back(Slot::Int);
            FrameSpec next{{Slot::Object}, {}, true, Slot::Int, false, false, false, false, false};
            edge = Edge::CallBody;
            target_id = bind_body(m, next, {});
            return;
        }
        if (owner == com_aware && callee.name == "PossiblyComWrappersObject") {
            const auto& m = method(com_aware, "PossiblyComWrappersObject", {0, 1, 2, 0x1c}, 0x93u, 0x100u);
            require(m.token == callee.token, "invalid ComAwareWeakReference.PossiblyComWrappersObject call");
            state.take(Slot::Object);
            state.stack.push_back(Slot::Int);
            FrameSpec next{{Slot::Object}, {Slot::FnPtr}, true, Slot::Int, false, false, false, false, false};
            edge = Edge::CallBody;
            target_id = bind_body(m, next, {7, 1, 0x1b, 0, 1, 2, 0x1c});
            return;
        }
        if (owner == com_aware && callee.name == "SetComInfoInConstructor") {
            const auto& m = method(com_aware, "SetComInfoInConstructor",
                                   {0, 2, 1, 0x10, 0x18, 0x12, com_info}, 0x93u, 0x8u);
            require(m.token == callee.token, "invalid SetComInfoInConstructor call");
            state.take(Slot::ComInfo);
            state.take(Slot::LocalAddr);
            edge = Edge::UnsupportedBranch;
            return;
        }
        if (owner == com_aware && callee.name == "SetTarget") {
            const auto& m = method(com_aware, "SetTarget",
                                   {0, 3, 1, 0x10, 0x18, 0x1c, 0x12, com_info}, 0x93u, 0x8u);
            require(m.token == callee.token, "invalid ComAwareWeakReference.SetTarget call");
            state.take(Slot::ComInfo);
            state.take(Slot::Object);
            state.take(Slot::LocalAddr);
            edge = Edge::UnsupportedBranch;
            return;
        }
        if (owner == com_aware && callee.name == "GetFromTaggedReference") {
            const auto& m = method(com_aware, "GetFromTaggedReference",
                                   {0, 1, 0x12, com_aware, 0x18}, 0x93u, 0x100u);
            require(m.token == callee.token, "invalid GetFromTaggedReference call");
            state.take(Slot::IntPtr);
            state.stack.push_back(Slot::ComAware);
            edge = Edge::UnsupportedBranch;
            return;
        }
        if (owner == sr_type && callee.name == "get_InvalidOperation_HandleIsNotInitialized") {
            const auto& m = method(sr_type, "get_InvalidOperation_HandleIsNotInitialized", {0, 0, 0x0e}, 0x893u);
            require(m.token == callee.token, "invalid SR.get_InvalidOperation_HandleIsNotInitialized call");
            state.stack.push_back(Slot::Text);
            FrameSpec next{{}, {}, true, Slot::Text, false, false, false, true, false};
            edge = Edge::CallBody;
            target_id = bind_body(m, next, {});
            return;
        }
        if (owner == sr_type && callee.name == "GetResourceString") {
            const auto& m = method(sr_type, "GetResourceString", {0, 1, 0x0e, 0x0e}, 0x93u);
            require(m.token == callee.token && caller.is_sr_getter, "invalid SR.GetResourceString call");
            state.take(Slot::Text);
            state.stack.push_back(Slot::Text);
            edge = Edge::ServiceResource;
            target_id = register_service(m);
            return;
        }
        require(false, "unsupported call target in weak reference CoreLib IL");
    }

    void bind_entry(uint32_t method_token, const typed::Call& call) {
        using Op = typed::root_bind::Op;
        const auto op = static_cast<Op>(call.id);
        const bool generic = call.owner != typed::root_bind::untyped;
        graph.generic_owner = generic;
        if (!generic) {
            switch (op) {
            case Op::NewWeak: {
                const bool with_track = call.signature.parameters.size() == 2;
                const Pattern sig = with_track ? Pattern{0x20, 2, 1, 0x1c, 2} : Pattern{0x20, 1, 1, 0x1c};
                const auto& m = method(weak_type, ".ctor", sig, 0x1886u);
                require(m.token == method_token, "wrong WeakReference..ctor definition");
                std::vector<Slot> args = with_track
                    ? std::vector<Slot>{Slot::This, Slot::Object, Slot::Int}
                    : std::vector<Slot>{Slot::This, Slot::Object};
                bind_body(m, {std::move(args), {}, false, Slot::Int, true, false, false, false, false}, {});
                return;
            }
            case Op::Tracks: {
                const auto& m = method(weak_type, "get_TrackResurrection", {0x20, 0, 2}, 0x9c6u);
                require(m.token == method_token, "wrong WeakReference.get_TrackResurrection definition");
                bind_body(m, {{Slot::This}, {}, true, Slot::Int, false, false, false, false, false}, {});
                return;
            }
            case Op::Alive: {
                const auto& m = method(weak_type, "get_IsAlive", {0x20, 0, 2}, 0x9c6u);
                require(m.token == method_token, "wrong WeakReference.get_IsAlive definition");
                bind_body(m, {{Slot::This}, {Slot::IntPtr}, true, Slot::Int, false, false, false, false, false},
                          {7, 1, 0x18});
                return;
            }
            case Op::GetTarget: {
                const auto& m = method(weak_type, "get_Target", {0x20, 0, 0x1c}, 0x9c6u, 0x100u);
                require(m.token == method_token, "wrong WeakReference.get_Target definition");
                bind_body(m, {{Slot::This}, {Slot::IntPtr, Slot::ComAware}, true, Slot::Object,
                              false, false, false, false, false}, {7, 2, 0x18, 0x12, com_aware});
                return;
            }
            case Op::SetTarget: {
                const auto& m = method(weak_type, "set_Target", {0x20, 1, 1, 0x1c}, 0x9c6u);
                require(m.token == method_token, "wrong WeakReference.set_Target definition");
                bind_body(m, {{Slot::This, Slot::Object}, {Slot::IntPtr, Slot::ComInfo}, false, Slot::Int,
                              false, false, false, false, false}, {7, 2, 0x18, 0x12, com_info});
                return;
            }
            default: require(false, "unsupported WeakReference entry op");
            }
        }
        switch (op) {
        case Op::NewWeak: {
            const bool with_track = call.signature.parameters.size() == 2;
            const Pattern sig = with_track ? Pattern{0x20, 2, 1, 0x13, 0, 2} : Pattern{0x20, 1, 1, 0x13, 0};
            const auto& m = method(weak_generic, ".ctor", sig, 0x1886u);
            require(m.token == method_token, "wrong WeakReference`1..ctor definition");
            std::vector<Slot> args = with_track
                ? std::vector<Slot>{Slot::This, Slot::Target, Slot::Int}
                : std::vector<Slot>{Slot::This, Slot::Target};
            bind_body(m, {std::move(args), {}, false, Slot::Int, true, false, false, false, true}, {});
            return;
        }
        case Op::TryGet: {
            const auto& m = method(weak_generic, "TryGetTarget", {0x20, 1, 2, 0x10, 0x13, 0}, 0x86u, 0x100u);
            require(m.token == method_token, "wrong WeakReference`1.TryGetTarget definition");
            bind_body(m, {{Slot::This, Slot::OutTarget}, {Slot::Target}, true, Slot::Int,
                          false, false, false, false, true}, {7, 1, 0x13, 0});
            return;
        }
        case Op::SetTarget: {
            const auto& m = method(weak_generic, "SetTarget", {0x20, 1, 1, 0x13, 0}, 0x86u);
            require(m.token == method_token, "wrong WeakReference`1.SetTarget definition");
            bind_body(m, {{Slot::This, Slot::Target}, {Slot::IntPtr, Slot::ComInfo}, false, Slot::Int,
                          false, false, false, false, true}, {7, 2, 0x18, 0x12, com_info});
            return;
        }
        default: require(false, "unsupported WeakReference`1 entry op");
        }
    }
};

}  // namespace weak_ref_binding
}  // namespace

const typed::LinkedWeakReference* ManagedCalls::weak_ref(const Image& source, uint32_t member) const {
    if (!index_) return nullptr;
    const auto found = index_->weak_refs.find({&source, member});
    return found == index_->weak_refs.end() ? nullptr : found->second.get();
}

size_t ManagedCalls::bind_weak_ref(const typed::Module& source, uint32_t member, const typed::Call& call) {
    using pair_binding::require;
    if (!typed::root_bind::weak_ref_op(call) || member >> 24 != 10u || member != call.method)
        return 0;
    if (const auto* prior = weak_ref(source.image, member)) {
        require(prior->matches(call), "invalid cached weak reference call");
        return prior->bytes;
    }

    const bool generic = call.owner != typed::root_bind::untyped;
    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name;
        });
    };
    if (!loaded("System.Private.CoreLib")) return 0;

    std::string assembly;
    metadata::LinkedGenericRef path{};
    MemberIdentity ref{};
    if (!generic) {
        if (metadata::read_member_identity(source.pe, source.tables, member, ref) ||
            ref.type != "System.WeakReference")
            throw ParseError{4, 0, "invalid WeakReference member reference"};
        assembly = ref.assembly;
    } else {
        path = metadata::read_linked_generic_ref(source.pe, source.tables, member);
        require(path.assembly_ref && path.type == "System.WeakReference`1",
                "invalid WeakReference`1 member reference");
        assembly = metadata::read_assembly_ref(source.pe, source.tables, path.assembly_ref);
    }
    require(assembly == runtime_identity || assembly == core_identity, "invalid weak reference assembly");
    if (assembly == runtime_identity && !loaded("System.Runtime")) return 0;

    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);

    uint32_t owner_token = 0;
    uint32_t method_token = 0;
    const Module* core_ptr = nullptr;
    if (!generic) {
        const auto target = index_->catalog.resolve(ref.assembly, ref.type);
        const auto& core = *index_->modules.at(target.module);
        require(core.identity == core_identity && !core.module_init && &core.image != &source.image &&
                (!index_->private_scope || index_->registered_framework.count(&core.image)),
                "invalid WeakReference implementation image");
        const auto slot = metadata::resolve_method_hierarchy(from.signatures(), member,
                                                             core.signatures(), index_->catalog);
        owner_token = 0x02000000u | target.type_rid;
        require(slot.member_token == member && slot.referenced_module == target.module &&
                slot.declaring_module == target.module && slot.hierarchy.size() == 1 &&
                slot.declaring_type == owner_token && slot.target_mvid == core.image.mvid &&
                slot.declaring_arguments.empty() && slot.base_arguments.empty(),
                "invalid WeakReference method closure");
        method_token = slot.method_token;
        core_ptr = &core;
    } else {
        const auto target = index_->catalog.resolve(from.index, path.assembly_ref, path.type);
        const auto& core = *index_->modules.at(target.module);
        require(core.identity == core_identity && !core.module_init && &core.image != &source.image &&
                (!index_->private_scope || index_->registered_framework.count(&core.image)),
                "invalid WeakReference`1 implementation image");
        const auto closed = metadata::close_instance_hierarchy(from.pe, from.tables, member,
                                                               core.pe, core.tables, {}, {}, index_->catalog);
        owner_token = 0x02000000u | target.type_rid;
        require(closed.origin.token == member && closed.origin.mvid == source.image.mvid &&
                closed.target_mvid == core.image.mvid &&
                closed.target_assembly == core.image.assembly_identity &&
                closed.referenced_module == target.module && closed.declaring_module == target.module &&
                closed.hierarchy.size() == 1 && closed.declaring_type == owner_token &&
                closed.declaring_arguments.size() == 1 && closed.arguments.empty(),
                "invalid WeakReference`1 method closure");
        method_token = closed.method_token;
        core_ptr = &core;
    }

    auto graph = std::make_unique<typed::LinkedWeakReference>();
    graph->core = &core_ptr->view();
    graph->binding = call;
    weak_ref_binding::Binder binder{{*core_ptr, core_ptr->tables, 0, 0}, *graph, index_->catalog};
    binder.check_types();
    require(owner_token == (generic ? binder.weak_generic : binder.weak_type),
            "mismatched weak reference owner definition");
    binder.bind_entry(method_token, call);
    require(!graph->bodies.empty() && graph->entry().method->token == method_token && graph->matches(call),
            "incomplete weak reference binding");

    const auto bytes = graph->bytes;
    index_->weak_refs.emplace(std::make_pair(&source.image, member), std::move(graph));
    return bytes;
}
