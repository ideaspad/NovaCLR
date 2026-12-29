// Included in novaclr::vm by managed_calls.cpp. Validates original CoreLib
// System.Collections.Generic.KeyValuePair<TKey, TValue> and KeyValuePair.Create
// definitions, field layouts and decoded IL before publishing a call.
namespace typed {
namespace kvp_detail {

constexpr uint32_t mask = 0xffffffu;

[[noreturn]] inline void reject(const char* reason) {
    throw metadata::ParseError{5, 0, reason};
}

inline void require(bool ok, const char* reason = "unsupported linked KeyValuePair body") {
    if (!ok) reject(reason);
}

inline const Method& method_def(const Module& core, uint32_t token) {
    const auto row = token & mask;
    require((token >> 24) == 6u && row && row <= core.image.methods.size(), "invalid KeyValuePair MethodDef");
    const auto& m = core.image.methods[row - 1];
    require(m.token == token && m.rva && !(m.impl_flags & ~0x0348u), "invalid KeyValuePair method flags");
    return m;
}

inline const Method& find_method(const Module& core, uint32_t owner, std::string_view name,
                                 const std::vector<uint8_t>& sig, uint32_t flags) {
    const auto& t = core.tables;
    const auto rid = owner & mask;
    const auto first = t.get(2, rid, 5);
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    const Method* found = nullptr;
    for (auto i = first; i < end; ++i) {
        const auto& m = core.image.methods.at(i - 1);
        if (m.name != name) continue;
        const auto blob = t.blob(t.get(6, i, 4));
        if (blob.size != sig.size() ||
            !std::equal(sig.begin(), sig.end(), core.image.bytes.data() + blob.offset)) continue;
        require(!found && m.token == (0x06000000u | i) && m.flags == flags && m.rva &&
                !(m.impl_flags & ~0x0348u) && core.owners.at(m.token) == owner,
                "invalid KeyValuePair target method");
        found = &m;
    }
    require(found != nullptr, "missing KeyValuePair target method");
    return *found;
}

inline bool match_open_pair_spec(const Module& core, uint32_t spec_rid, uint32_t pair_owner, bool method_vars) {
    const auto& t = core.tables;
    if (!spec_rid || spec_rid > t.count(27)) return false;
    Shape shape(core, t.blob(t.get(27, spec_rid, 0)));
    uint32_t def = 0;
    const uint8_t var = method_vars ? 0x1eu : 0x13u;
    return shape.take({0x15, 0x11}) && shape.type_def(def) && def == pair_owner &&
           shape.end({2, var, 0, var, 1});
}

inline void check_deconstruct_out_params(const Module& core, const Method& m) {
    const auto& t = core.tables;
    const auto rid = m.token & mask;
    const auto first = t.get(6, rid, 5);
    const auto end = rid == t.count(6) ? t.count(8) + 1 : t.get(6, rid + 1, 5);
    bool out1 = false, out2 = false;
    for (auto p = first; p < end; ++p) {
        const auto flags = t.get(8, p, 0);
        const auto seq = t.get(8, p, 1);
        if (seq == 1) { require((flags & 0x03u) == 0x02u, "KeyValuePair.Deconstruct key not out"); out1 = true; }
        if (seq == 2) { require((flags & 0x03u) == 0x02u, "KeyValuePair.Deconstruct value not out"); out2 = true; }
    }
    require(out1 && out2, "missing KeyValuePair.Deconstruct out metadata");
}

}  // namespace kvp_detail

Call LinkedKeyValuePair::candidate(const Module& source, uint32_t token, const Function& scope,
                                   Op& op, uint16_t& key_code, uint16_t& val_code) {
    const auto& t = source.tables;
    if (scope.origin) return {};
    const auto* methods = scope.method_arguments.empty() ? nullptr : &scope.method_arguments;
    const auto* types = scope.declaring_arguments.empty() ? nullptr : &scope.declaring_arguments;

    // Static generic factory: KeyValuePair.Create<TKey, TValue>(TKey, TValue)
    if ((token >> 24) == 43u) {
        const auto rid = token & kvp_detail::mask;
        if (!rid || rid > t.count(43)) return {};
        const auto coded = t.get(43, rid, 0);
        if (!(coded & 1u)) return {};
        const auto mrid = coded >> 1;
        if (!mrid || mrid > t.count(10)) return {};
        const auto parent = t.get(10, mrid, 0);
        if ((parent & 7u) != 1u || !runtime_type(source, parent >> 3, "KeyValuePair", map_namespace))
            return {};
        if (t.string(t.get(10, mrid, 1)) != "Create") return {};
        Shape sig(source, t.blob(t.get(10, mrid, 2)));
        uint32_t pair_ref = 0;
        if (!sig.take({0x10, 2, 2, 0x15, 0x11}) || !sig.type_ref(pair_ref) ||
            !kvp_slot::is_closed_pair_ref(source, pair_ref) ||
            !sig.end({2, 0x1e, 0, 0x1e, 1, 0x1e, 0, 0x1e, 1})) {
            kvp_detail::reject("invalid KeyValuePair.Create signature");
        }
        const metadata::GenericScope gscope{
            static_cast<uint32_t>(types ? types->size() : 0u),
            static_cast<uint32_t>(methods ? methods->size() : 0u)};
        const auto spec = metadata::read_method_spec(source.pe, t, token, gscope);
        if (spec.arguments.size() != 2) kvp_detail::reject("invalid KeyValuePair.Create arity");
        const auto k = kvp_slot::encode_node(source, spec.arguments[0], methods, types);
        const auto v = kvp_slot::encode_node(source, spec.arguments[1], methods, types);
        const auto pair = kvp_slot::pair_type(k, v);
        if (!kvp_slot::valid_pair(source, pair)) return {};
        op = Op::Create;
        key_code = k;
        val_code = v;
        return {{pair, {kvp_slot::value_type(source, k), kvp_slot::value_type(source, v)}, false},
                {}, token, Builtin::LinkedKeyValuePair, static_cast<uint32_t>(Op::Create)};
    }

    // Instance methods on KeyValuePair<TKey, TValue>: .ctor, get_Key, get_Value, Deconstruct
    if ((token >> 24) != 10u) return {};
    const auto row = token & kvp_detail::mask;
    if (!row || row > t.count(10)) return {};
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4u) return {};
    const auto spec_rid = parent >> 3;
    if (!spec_rid || spec_rid > t.count(27)) return {};
    // Quick prefix check before full TypeSpec decoding so unrelated TypeSpecs pay minimal cost.
    Shape head(source, t.blob(t.get(27, spec_rid, 0)));
    uint32_t ref_tok = 0;
    if (!head.take({0x15, 0x11}) || !head.type_ref(ref_tok) ||
        !kvp_slot::is_closed_pair_ref(source, ref_tok)) return {};

    const auto name = t.string(t.get(10, row, 1));
    if (name != ".ctor" && name != "get_Key" && name != "get_Value" && name != "Deconstruct")
        return {};

    const auto pair = kvp_slot::parse_pair_spec(source, 0x1b000000u | spec_rid, methods, types);
    if (!kvp_slot::valid_pair(source, pair)) return {};
    const auto [k, v] = kvp_slot::split_pair(pair);
    const Shape sig(source, t.blob(t.get(10, row, 2)));
    const auto key_t = kvp_slot::value_type(source, k);
    const auto val_t = kvp_slot::value_type(source, v);

    if (name == ".ctor") {
        if (!sig.end({0x20, 2, 1, 0x13, 0, 0x13, 1}))
            kvp_detail::reject("invalid KeyValuePair constructor signature");
        op = Op::Ctor;
        key_code = k;
        val_code = v;
        return {{{}, {key_t, val_t}, true}, pair, token,
                Builtin::LinkedKeyValuePair, static_cast<uint32_t>(Op::Ctor)};
    }
    if (name == "get_Key") {
        if (!sig.end({0x20, 0, 0x13, 0}))
            kvp_detail::reject("invalid KeyValuePair.get_Key signature");
        op = Op::Key;
        key_code = k;
        val_code = v;
        return {{key_t, {}, true}, pair, token,
                Builtin::LinkedKeyValuePair, static_cast<uint32_t>(Op::Key)};
    }
    if (name == "get_Value") {
        if (!sig.end({0x20, 0, 0x13, 1}))
            kvp_detail::reject("invalid KeyValuePair.get_Value signature");
        op = Op::Value;
        key_code = k;
        val_code = v;
        return {{val_t, {}, true}, pair, token,
                Builtin::LinkedKeyValuePair, static_cast<uint32_t>(Op::Value)};
    }
    if (!sig.end({0x20, 2, 1, 0x10, 0x13, 0, 0x10, 0x13, 1}))
        kvp_detail::reject("invalid KeyValuePair.Deconstruct signature");
    const auto out_k = kvp_slot::out_address_type(source, k);
    const auto out_v = kvp_slot::out_address_type(source, v);
    if (out_k.kind == Kind::Void || out_v.kind == Kind::Void)
        kvp_detail::reject("unsupported KeyValuePair.Deconstruct output type");
    op = Op::Deconstruct;
    key_code = k;
    val_code = v;
    return {{{}, {out_k, out_v}, true}, pair, token,
            Builtin::LinkedKeyValuePair, static_cast<uint32_t>(Op::Deconstruct)};
}

struct LinkedKeyValuePair::Binder {
    LinkedKeyValuePair& graph;
    const Module& core;
    uint32_t pair_owner;
    uint32_t factory_owner;

    void check_pair_layout() const {
        const auto& t = core.tables;
        const auto row = pair_owner & kvp_detail::mask;
        kvp_detail::require((pair_owner >> 24) == 2u && row && row <= t.count(2) &&
                            t.get(2, row, 0) == 0x102109u &&
                            t.string(t.get(2, row, 1)) == "KeyValuePair`2" &&
                            t.string(t.get(2, row, 2)) == map_namespace,
                            "invalid KeyValuePair TypeDef");
        const auto base = t.get(2, row, 3);
        kvp_detail::require(!(base & 3u) && (base >> 2) && (base >> 2) <= t.count(2) &&
                            t.string(t.get(2, base >> 2, 1)) == "ValueType" &&
                            t.string(t.get(2, base >> 2, 2)) == "System",
                            "invalid KeyValuePair base type");
        // Verify two unconstrained generic parameters !0 and !1.
        uint32_t gcount = 0;
        for (uint32_t i = 1; i <= t.count(42); ++i) {
            if (t.get(42, i, 2) != (row << 1)) continue;
            kvp_detail::require(t.get(42, i, 0) == gcount && !t.get(42, i, 1),
                                "invalid KeyValuePair generic parameter");
            for (uint32_t c = 1; c <= t.count(44); ++c)
                kvp_detail::require(t.get(44, c, 0) != i, "unexpected KeyValuePair constraint");
            ++gcount;
        }
        kvp_detail::require(gcount == 2u, "invalid KeyValuePair generic arity");
        const auto first = t.get(2, row, 4);
        const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
        kvp_detail::require(first && end == first + 2u && end <= t.count(4) + 1u &&
                            t.get(4, first, 0) == 0x21u && t.string(t.get(4, first, 1)) == "key" &&
                            Shape(core, t.blob(t.get(4, first, 2))).end({6, 0x13, 0}) &&
                            t.get(4, first + 1, 0) == 0x21u && t.string(t.get(4, first + 1, 1)) == "value" &&
                            Shape(core, t.blob(t.get(4, first + 1, 2))).end({6, 0x13, 1}),
                            "invalid KeyValuePair field layout");
    }

    void check_factory_type() const {
        const auto& t = core.tables;
        const auto row = factory_owner & kvp_detail::mask;
        kvp_detail::require((factory_owner >> 24) == 2u && row && row <= t.count(2) &&
                            t.get(2, row, 0) == 0x100181u &&
                            t.string(t.get(2, row, 1)) == "KeyValuePair" &&
                            t.string(t.get(2, row, 2)) == map_namespace,
                            "invalid KeyValuePair static class");
        const auto base = t.get(2, row, 3);
        kvp_detail::require(!(base & 3u) && (base >> 2) && (base >> 2) <= t.count(2) &&
                            t.string(t.get(2, base >> 2, 1)) == "Object" &&
                            t.string(t.get(2, base >> 2, 2)) == "System",
                            "invalid KeyValuePair static base");
    }

    Step field_ref(uint32_t token) const {
        const auto& t = core.tables;
        const auto row = token & kvp_detail::mask;
        kvp_detail::require((token >> 24) == 10u && row && row <= t.count(10),
                            "invalid KeyValuePair field MemberRef");
        const auto parent = t.get(10, row, 0);
        kvp_detail::require((parent & 7u) == 4u &&
                            kvp_detail::match_open_pair_spec(core, parent >> 3, pair_owner, false),
                            "wrong KeyValuePair field owner");
        const auto name = t.string(t.get(10, row, 1));
        const Shape sig(core, t.blob(t.get(10, row, 2)));
        if (name == "key" && sig.end({6, 0x13, 0})) return Step::FieldKey;
        kvp_detail::require(name == "value" && sig.end({6, 0x13, 1}), "unknown KeyValuePair field");
        return Step::FieldValue;
    }

    void decode_body(size_t slot, const Method& m) {
        auto& body = graph.bodies_.at(slot);
        auto& fn = body.fn;
        kvp_detail::require(!fn.method && m.il_size && m.il_size <= 256 && m.max_stack && m.max_stack <= 8 &&
                            !m.has_sections && !m.local_signature && !m.local_count,
                            "invalid KeyValuePair IL body bounds");
        fn.method = &m;
        fn.origin = &core.image;
        fn.owner = core.owners.at(m.token);
        decode(core, fn);
        kvp_detail::require(!fn.code.empty(), "empty KeyValuePair IL body");
        for (const auto& ins : fn.code) {
            kvp_detail::require(!ins.constraint && !ins.read_only && !ins.is_volatile &&
                                !ins.tail && !ins.alignment,
                                "unsupported KeyValuePair IL prefix");
        }
        body.steps.assign(fn.code.size(), Step::None);
        graph.bytes_ += m.il_size;
    }

    void verify_ctor(size_t slot, const Method& m) {
        kvp_detail::require(m.name == ".ctor" && m.flags == 0x1886u && core.owners.at(m.token) == pair_owner &&
                            Shape(core, {m.signature_offset, m.signature_size}).end({0x20, 2, 1, 0x13, 0, 0x13, 1}),
                            "invalid KeyValuePair .ctor definition");
        decode_body(slot, m);
        auto& body = graph.bodies_[slot];
        enum class Tag { Receiver, KeyArg, ValArg };
        std::vector<Tag> stack;
        bool wrote_key = false, wrote_val = false;
        const bool same_types = graph.key_code_ == graph.val_code_;
        for (size_t pc = 0; pc < body.fn.code.size(); ++pc) {
            const auto& ins = body.fn.code[pc];
            switch (ins.op) {
            case 0x00: break;
            case 0x02: stack.push_back(Tag::Receiver); break;
            case 0x03: stack.push_back(Tag::KeyArg); break;
            case 0x04: stack.push_back(Tag::ValArg); break;
            case 0x7d: {
                kvp_detail::require(stack.size() >= 2, "KeyValuePair .ctor stack underflow");
                const auto val = stack.back();
                stack.pop_back();
                const auto recv = stack.back();
                stack.pop_back();
                kvp_detail::require(recv == Tag::Receiver, "KeyValuePair .ctor stfld requires this");
                const auto step = field_ref(ins.operand);
                if (step == Step::FieldKey) {
                    kvp_detail::require(!wrote_key && (val == Tag::KeyArg || (same_types && val == Tag::ValArg)),
                                        "invalid KeyValuePair .ctor key store");
                    wrote_key = true;
                } else {
                    kvp_detail::require(!wrote_val && (val == Tag::ValArg || (same_types && val == Tag::KeyArg)),
                                        "invalid KeyValuePair .ctor value store");
                    wrote_val = true;
                }
                body.steps[pc] = step;
                break;
            }
            case 0x2a:
                kvp_detail::require(pc + 1 == body.fn.code.size() && stack.empty() && wrote_key && wrote_val,
                                    "incomplete KeyValuePair .ctor initialization");
                return;
            default:
                kvp_detail::reject("unsupported KeyValuePair .ctor instruction");
            }
            kvp_detail::require(stack.size() <= m.max_stack, "KeyValuePair .ctor stack overflow");
        }
        kvp_detail::reject("missing KeyValuePair .ctor return");
    }

    void verify_getter(size_t slot, const Method& m, bool is_value) {
        const uint8_t var = is_value ? 1u : 0u;
        kvp_detail::require(m.name == (is_value ? "get_Value" : "get_Key") && m.flags == 0x886u &&
                            core.owners.at(m.token) == pair_owner &&
                            Shape(core, {m.signature_offset, m.signature_size}).end({0x20, 0, 0x13, var}),
                            "invalid KeyValuePair getter definition");
        decode_body(slot, m);
        auto& body = graph.bodies_[slot];
        enum class Tag { Receiver, Result };
        std::vector<Tag> stack;
        for (size_t pc = 0; pc < body.fn.code.size(); ++pc) {
            const auto& ins = body.fn.code[pc];
            switch (ins.op) {
            case 0x00: break;
            case 0x02: stack.push_back(Tag::Receiver); break;
            case 0x7b: {
                kvp_detail::require(!stack.empty() && stack.back() == Tag::Receiver,
                                    "KeyValuePair getter ldfld requires this");
                stack.pop_back();
                const auto step = field_ref(ins.operand);
                // Open IL verification distinguishes !0 from !1 even when closed types coincide.
                kvp_detail::require(step == (is_value ? Step::FieldValue : Step::FieldKey),
                                    "KeyValuePair getter reads wrong field");
                body.steps[pc] = step;
                stack.push_back(Tag::Result);
                break;
            }
            case 0x2a:
                kvp_detail::require(pc + 1 == body.fn.code.size() && stack.size() == 1 &&
                                    stack.back() == Tag::Result,
                                    "invalid KeyValuePair getter return");
                return;
            default:
                kvp_detail::reject("unsupported KeyValuePair getter instruction");
            }
            kvp_detail::require(stack.size() <= m.max_stack, "KeyValuePair getter stack overflow");
        }
        kvp_detail::reject("missing KeyValuePair getter return");
    }

    void verify_deconstruct(const Method& m) {
        kvp_detail::require(m.name == "Deconstruct" && m.flags == 0x86u && core.owners.at(m.token) == pair_owner &&
                            Shape(core, {m.signature_offset, m.signature_size})
                                .end({0x20, 2, 1, 0x10, 0x13, 0, 0x10, 0x13, 1}),
                            "invalid KeyValuePair.Deconstruct definition");
        kvp_detail::check_deconstruct_out_params(core, m);
        decode_body(0, m);
        auto& body = graph.bodies_[0];
        const auto& t = core.tables;
        enum class Tag { Receiver, OutKey, OutVal, KeyVal, ValVal };
        std::vector<Tag> stack;
        bool wrote_key = false, wrote_val = false;
        const auto& get_key = kvp_detail::find_method(core, pair_owner, "get_Key", {0x20, 0, 0x13, 0}, 0x886u);
        const auto& get_val = kvp_detail::find_method(core, pair_owner, "get_Value", {0x20, 0, 0x13, 1}, 0x886u);
        bool bound_key = false, bound_val = false;
        for (size_t pc = 0; pc < body.fn.code.size(); ++pc) {
            const auto& ins = body.fn.code[pc];
            switch (ins.op) {
            case 0x00: break;
            case 0x02: stack.push_back(Tag::Receiver); break;
            case 0x03: stack.push_back(Tag::OutKey); break;
            case 0x04: stack.push_back(Tag::OutVal); break;
            case 0x28: {
                kvp_detail::require(!stack.empty() && stack.back() == Tag::Receiver,
                                    "KeyValuePair.Deconstruct call requires this");
                stack.pop_back();
                const auto row = ins.operand & kvp_detail::mask;
                kvp_detail::require((ins.operand >> 24) == 10u && row && row <= t.count(10),
                                    "invalid KeyValuePair.Deconstruct call operand");
                const auto parent = t.get(10, row, 0);
                kvp_detail::require((parent & 7u) == 4u &&
                                    kvp_detail::match_open_pair_spec(core, parent >> 3, pair_owner, false),
                                    "wrong KeyValuePair.Deconstruct callee owner");
                const auto name = t.string(t.get(10, row, 1));
                const Shape sig(core, t.blob(t.get(10, row, 2)));
                if (name == "get_Key" && sig.end({0x20, 0, 0x13, 0})) {
                    if (!bound_key) { verify_getter(1, get_key, false); bound_key = true; }
                    body.steps[pc] = Step::CallKey;
                    stack.push_back(Tag::KeyVal);
                } else if (name == "get_Value" && sig.end({0x20, 0, 0x13, 1})) {
                    if (!bound_val) { verify_getter(2, get_val, true); bound_val = true; }
                    body.steps[pc] = Step::CallValue;
                    stack.push_back(Tag::ValVal);
                } else {
                    kvp_detail::reject("unexpected KeyValuePair.Deconstruct callee");
                }
                break;
            }
            case 0x81: {
                kvp_detail::require(stack.size() >= 2, "KeyValuePair.Deconstruct stobj underflow");
                const auto val = stack.back();
                stack.pop_back();
                const auto dst = stack.back();
                stack.pop_back();
                const auto row = ins.operand & kvp_detail::mask;
                kvp_detail::require((ins.operand >> 24) == 27u && row && row <= t.count(27),
                                    "invalid KeyValuePair.Deconstruct stobj token");
                const Shape spec(core, t.blob(t.get(27, row, 0)));
                if (spec.end({0x13, 0})) {
                    kvp_detail::require(!wrote_key && dst == Tag::OutKey && val == Tag::KeyVal,
                                        "invalid KeyValuePair.Deconstruct key store");
                    wrote_key = true;
                    body.steps[pc] = Step::StoreKey;
                } else if (spec.end({0x13, 1})) {
                    kvp_detail::require(!wrote_val && dst == Tag::OutVal && val == Tag::ValVal,
                                        "invalid KeyValuePair.Deconstruct value store");
                    wrote_val = true;
                    body.steps[pc] = Step::StoreValue;
                } else {
                    kvp_detail::reject("invalid KeyValuePair.Deconstruct stobj type");
                }
                break;
            }
            case 0x2a:
                kvp_detail::require(pc + 1 == body.fn.code.size() && stack.empty() &&
                                    wrote_key && wrote_val && bound_key && bound_val,
                                    "incomplete KeyValuePair.Deconstruct body");
                return;
            default:
                kvp_detail::reject("unsupported KeyValuePair.Deconstruct instruction");
            }
            kvp_detail::require(stack.size() <= m.max_stack, "KeyValuePair.Deconstruct stack overflow");
        }
        kvp_detail::reject("missing KeyValuePair.Deconstruct return");
    }

    void verify_create(const Method& m) {
        check_factory_type();
        Shape sig(core, {m.signature_offset, m.signature_size});
        uint32_t ret_def = 0;
        kvp_detail::require(m.name == "Create" && m.flags == 0x96u && core.owners.at(m.token) == factory_owner &&
                            sig.take({0x10, 2, 2, 0x15, 0x11}) && sig.type_def(ret_def) && ret_def == pair_owner &&
                            sig.end({2, 0x1e, 0, 0x1e, 1, 0x1e, 0, 0x1e, 1}),
                            "invalid KeyValuePair.Create definition");
        decode_body(0, m);
        auto& body = graph.bodies_[0];
        const auto& t = core.tables;
        enum class Tag { KeyArg, ValArg, PairResult };
        std::vector<Tag> stack;
        const auto& ctor = kvp_detail::find_method(core, pair_owner, ".ctor",
                                                   {0x20, 2, 1, 0x13, 0, 0x13, 1}, 0x1886u);
        bool bound_ctor = false;
        for (size_t pc = 0; pc < body.fn.code.size(); ++pc) {
            const auto& ins = body.fn.code[pc];
            switch (ins.op) {
            case 0x00: break;
            case 0x02: stack.push_back(Tag::KeyArg); break;
            case 0x03: stack.push_back(Tag::ValArg); break;
            case 0x73: {
                kvp_detail::require(stack.size() >= 2 && !bound_ctor, "invalid KeyValuePair.Create newobj stack");
                const auto v = stack.back();
                stack.pop_back();
                const auto k = stack.back();
                stack.pop_back();
                kvp_detail::require(k == Tag::KeyArg && v == Tag::ValArg,
                                    "KeyValuePair.Create passes wrong argument order");
                const auto row = ins.operand & kvp_detail::mask;
                kvp_detail::require((ins.operand >> 24) == 10u && row && row <= t.count(10),
                                    "invalid KeyValuePair.Create newobj operand");
                const auto parent = t.get(10, row, 0);
                kvp_detail::require((parent & 7u) == 4u &&
                                    kvp_detail::match_open_pair_spec(core, parent >> 3, pair_owner, true) &&
                                    t.string(t.get(10, row, 1)) == ".ctor" &&
                                    Shape(core, t.blob(t.get(10, row, 2))).end({0x20, 2, 1, 0x13, 0, 0x13, 1}),
                                    "wrong KeyValuePair.Create constructor reference");
                verify_ctor(1, ctor);
                bound_ctor = true;
                body.steps[pc] = Step::CallCtor;
                stack.push_back(Tag::PairResult);
                break;
            }
            case 0x2a:
                kvp_detail::require(pc + 1 == body.fn.code.size() && stack.size() == 1 &&
                                    stack.back() == Tag::PairResult && bound_ctor,
                                    "invalid KeyValuePair.Create return");
                return;
            default:
                kvp_detail::reject("unsupported KeyValuePair.Create instruction");
            }
            kvp_detail::require(stack.size() <= m.max_stack, "KeyValuePair.Create stack overflow");
        }
        kvp_detail::reject("missing KeyValuePair.Create return");
    }
};

LinkedKeyValuePair::LinkedKeyValuePair(const Module& core, uint32_t pair_type_def, uint32_t factory_type_def,
                                       uint32_t target_method, const Call& call, Op op,
                                       uint16_t key_code, uint16_t val_code,
                                       uint8_t key_narrow, uint8_t val_narrow, Type key_type, Type val_type)
    : core_(core), binding_(call), op_(op), key_code_(key_code), val_code_(val_code),
      key_narrow_(key_narrow), val_narrow_(val_narrow), key_type_(key_type), val_type_(val_type) {
    const auto& method = kvp_detail::method_def(core, target_method);
    Binder binder{*this, core, pair_type_def, factory_type_def};
    binder.check_pair_layout();
    switch (op) {
    case Op::Ctor:        binder.verify_ctor(0, method); break;
    case Op::Key:         binder.verify_getter(0, method, false); break;
    case Op::Value:       binder.verify_getter(0, method, true); break;
    case Op::Deconstruct: binder.verify_deconstruct(method); break;
    case Op::Create:      binder.verify_create(method); break;
    }
}

}  // namespace typed

const typed::LinkedKeyValuePair* ManagedCalls::kvp(const Image& caller, uint32_t token,
                                                   const typed::Function& scope) const {
    if (!index_) return nullptr;
    const auto found = index_->kvp_calls.find({&caller, token, nullable_scope(scope, 0)});
    return found == index_->kvp_calls.end() ? nullptr : found->second.get();
}

const typed::LinkedKeyValuePair* ManagedCalls::bind_kvp(const typed::Module& source, uint32_t token,
                                                        const typed::Function& scope) {
    typed::LinkedKeyValuePair::Op op = typed::LinkedKeyValuePair::Op::Ctor;
    uint16_t key_code = 0, val_code = 0;
    const auto call = typed::LinkedKeyValuePair::candidate(source, token, scope, op, key_code, val_code);
    if (call.builtin != typed::Builtin::LinkedKeyValuePair) return nullptr;
    if (const auto* cached = kvp(source.image, token, scope)) {
        if (!cached->matches(call)) throw ParseError{4, 0, "inconsistent cached KeyValuePair call"};
        return cached;
    }
    const auto path = metadata::read_linked_generic_ref(source.pe, source.tables, token);
    if (!path.assembly_ref) throw ParseError{4, 0, "invalid KeyValuePair assembly reference"};
    const auto assembly = metadata::read_assembly_ref(source.pe, source.tables, path.assembly_ref);
    if (assembly != runtime_identity && assembly != core_identity)
        throw ParseError{4, 0, "invalid KeyValuePair assembly identity"};

    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name;
        });
    };
    const bool has_core = loaded("System.Private.CoreLib");
    const bool has_rt = loaded("System.Runtime");
    const bool legacy_int_pair = typed::kvp_slot::is_int_pair_elements(key_code, val_code);
    // Preserve legacy priority tests that run IntPair without any framework loaded.
    if (!has_core && !has_rt && legacy_int_pair && op != typed::LinkedKeyValuePair::Op::Deconstruct &&
        op != typed::LinkedKeyValuePair::Op::Create) return nullptr;
    if (!has_core && !has_rt && legacy_int_pair && key_code == 8u && val_code == 8u) return nullptr;
    if (!has_core || (assembly == runtime_identity && !has_rt))
        throw ParseError{5, 0, "missing KeyValuePair CoreLib dependency"};

    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto from_it = index_->by_image.find(&source.image);
    if (from_it == index_->by_image.end()) throw ParseError{4, 0, "unregistered KeyValuePair source"};
    const auto& from = *from_it->second;
    const auto target = index_->catalog.resolve(from.index, path.assembly_ref, path.type);
    const auto& core = *index_->modules.at(target.module);
    if (core.identity != core_identity || core.module_init || &core.image == &source.image ||
        !typed::linked_core_module(core.view()) ||
        (index_->private_scope && !index_->registered_framework.count(&core.image)))
        throw ParseError{4, 0, "invalid KeyValuePair implementation image"};

    const auto pair_resolved = index_->catalog.resolve(core_identity, "System.Collections.Generic.KeyValuePair`2");
    if (pair_resolved.module != target.module) throw ParseError{4, 0, "wrong KeyValuePair definition module"};
    const uint32_t pair_def = 0x02000000u | pair_resolved.type_rid;
    const uint32_t owner_def = 0x02000000u | target.type_rid;
    uint32_t factory_def = 0;
    if (op == typed::LinkedKeyValuePair::Op::Create) {
        if (path.type != "System.Collections.Generic.KeyValuePair")
            throw ParseError{4, 0, "wrong KeyValuePair.Create owner"};
        factory_def = owner_def;
    } else if (path.type != "System.Collections.Generic.KeyValuePair`2" || owner_def != pair_def) {
        throw ParseError{4, 0, "wrong KeyValuePair owner"};
    }

    // Close the caller MemberRef/MethodSpec against the registered CoreLib.
    const auto convert_args = [&](const std::vector<typed::Type>& list) {
        std::vector<metadata::TypeNode> nodes;
        nodes.reserve(list.size());
        for (const auto item : list) nodes.push_back(typed::generic_argument_node(source, item));
        return nodes;
    };
    const auto caller_types = convert_args(scope.declaring_arguments);
    const auto caller_methods = convert_args(scope.method_arguments);
    const auto closed = (op == typed::LinkedKeyValuePair::Op::Create)
        ? metadata::close_method_hierarchy(from.pe, from.tables, token, core.pe, core.tables,
                                           caller_types, caller_methods, index_->catalog)
        : metadata::close_instance_hierarchy(from.pe, from.tables, token, core.pe, core.tables,
                                             caller_types, caller_methods, index_->catalog);
    if (closed.origin.token != token || closed.origin.mvid != source.image.mvid ||
        closed.target_mvid != core.image.mvid || closed.target_assembly != core.image.assembly_identity ||
        closed.referenced_module != target.module || closed.declaring_module != target.module ||
        closed.hierarchy.size() != 1 || closed.declaring_type != owner_def)
        throw ParseError{4, 0, "invalid KeyValuePair closure"};
    const auto& target_method = typed::kvp_detail::method_def(core.view(), closed.method_token);
    if (core.needs_init(target_method)) throw ParseError{5, 0, "unsupported KeyValuePair initializer"};

    const auto key_t = typed::kvp_slot::value_type(source, key_code);
    const auto val_t = typed::kvp_slot::value_type(source, val_code);
    const auto key_narrow = typed::kvp_slot::narrow_tag(source, key_code);
    const auto val_narrow = typed::kvp_slot::narrow_tag(source, val_code);
    auto graph = std::make_unique<typed::LinkedKeyValuePair>(
        core.view(), pair_def, factory_def, closed.method_token, call, op,
        key_code, val_code, key_narrow, val_narrow, key_t, val_t);
    Index::ArraySite key{&source.image, token, nullable_scope(scope, 0)};
    return index_->kvp_calls.emplace(std::move(key), std::move(graph)).first->second.get();
}
