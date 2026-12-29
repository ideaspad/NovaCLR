// Included by managed_calls.cpp after dictionary_lookup_bind.inc.
namespace {
namespace pair_binding {

struct MutationBinder : Definitions {
    using M = typed::DictionaryMutation;
    M& graph;
    uint32_t entry, behavior, helpers, span, array, raw, raw_array, table, marshal, span_helpers, buffer;
    uint32_t comparer, contract, object, unsafe, helper, type, handle, runtime_type, intptr, math;
    uint32_t string_type, non_random, internal_string, resources, arg_error, range_error, argument;
    uint32_t in_attr, runtime_helpers, private_details;

    Pattern entry_type() const { return {0x15,0x11,entry,2,0x13,0,0x13,1}; }
    Pattern span_type() const { return {0x15,0x11,span,1,0x13,0}; }
    Pattern int_span_type() const { return {0x15,0x11,span,1,8}; }
    Pattern comparer_of(uint32_t var) const { return {0x15,0x12,comparer,1,0x13,var}; }
    Pattern contract_of(uint32_t var) const { return {0x15,0x12,contract,1,0x13,var}; }

    const typed::Instruction& at(M::Target target, size_t index) const {
        return graph.bodies[target].fn.code.at(index);
    }

    const Method& internal_call(uint32_t owner, std::string_view name, const Pattern& signature) const {
        const Method* found = nullptr;
        const auto rid = owner & mask;
        for (auto i = core.first(rid); i < core.first(rid + 1); ++i) {
            const auto& candidate = core.image.methods.at(i - 1);
            if (candidate.name != name || !match(tables.blob(tables.get(6, i, 4)), signature)) continue;
            require(!found && candidate.token == (0x06000000u | i) && candidate.flags == 0x96u &&
                    candidate.impl_flags == 0x1000u && !candidate.rva && !candidate.il_size &&
                    core.view().owners.at(candidate.token) == owner, "invalid dictionary internal call");
            found = &candidate;
        }
        require(found != nullptr, "missing dictionary internal call");
        return *found;
    }

    void bind(M::Target target, const Method& m, uint32_t peak, std::initializer_list<uint32_t> ops,
              const Pattern& locals = {}) {
        auto& body = graph.bodies[target];
        auto& fn = body.fn;
        const uint32_t limit = target == M::ArgumentName ? 2048u : target == M::TryInsert ? 1024u : 512u;
        require(!fn.method && !m.has_sections && m.il_size && m.il_size <= limit &&
                m.max_stack >= peak && m.max_stack <= 8, "invalid dictionary mutation bounds");
        if (!locals.empty()) {
            const auto rid = m.local_signature & mask;
            require(m.local_count == locals.at(1) && (m.local_signature >> 24) == 17 && rid &&
                    rid <= tables.count(17) && match(tables.blob(tables.get(17, rid, 0)), locals),
                    "invalid dictionary mutation locals");
        } else require(!m.local_signature && !m.local_count, "unexpected dictionary mutation locals");
        fn.owner = core.view().owners.at(m.token);
        fn.origin = &core.image;
        fn.method = &m;
        if (fn.owner == dictionary) fn.declaring_arguments = {{typed::Kind::I32}, {typed::Kind::I32}};
        else if (fn.owner == span) fn.declaring_arguments = {{typed::Kind::I32}};
        typed::decode(core.view(), fn);
        if (target == M::ArgumentName) {
            require(fn.code.size() >= 5 && fn.code[0].op == 2 && fn.code[1].op == 0x45 &&
                    fn.code[2].op == 0x38 && fn.code.size() == 5 + 2 * fn.code[1].targets.size() &&
                    fn.code[2].target == fn.code.size() - 2, "invalid dictionary argument-name switch");
            for (size_t i = 3; i < fn.code.size(); i += 2) {
                const auto slot = (i - 3) / 2;
                require(fn.code[i].op == 0x72 && fn.code[i + 1].op == 0x2a &&
                        (slot == fn.code[1].targets.size() || fn.code[1].targets[slot] == i),
                        "invalid dictionary argument-name target");
            }
        } else {
            require(fn.code.size() == ops.size(), "unsupported dictionary mutation body length");
            size_t pos = 0;
            for (auto op : ops) {
                const auto& ins = fn.code[pos];
                const bool constrained = (target == M::TryInsert && pos == 29) ||
                    ((target == M::Remove || target == M::RemoveOut) && pos == 24);
                require(ins.op == op && !ins.is_volatile && !ins.alignment && !ins.tail && !ins.read_only &&
                        (constrained ? ins.constraint != 0 : !ins.constraint),
                        "invalid dictionary mutation instruction");
                ++pos;
            }
        }
        for (const auto& ins : fn.code) {
            if (ins.op != 0x72 || graph.literals.count(ins.operand)) continue;
            auto text = metadata::UserStringHeap(core.pe).read(ins.operand, m.il_offset + ins.il + 1, 256);
            require(target == M::ArgumentName || !text.empty(), "empty dictionary mutation literal");
            graph.literal_units += text.size();
            graph.literals.emplace(ins.operand, std::move(text));
        }
        body.fields.assign(fn.code.size(), M::None);
        body.calls.assign(fn.code.size(), M::Size);
        graph.bytes += m.il_size;
    }

    void check_flow(M::Target target, std::initializer_list<uint32_t> jumps,
                    std::initializer_list<uint32_t> vars = {}) const {
        size_t j = 0, v = 0;
        for (const auto& ins : graph.bodies[target].fn.code) {
            if (ins.op >= 0x2b && ins.op <= 0x44)
                require(j < jumps.size() && ins.target == jumps.begin()[j++], "invalid dictionary mutation branch");
            if (ins.op == 0x0f || ins.op == 0x11 || ins.op == 0x12 || ins.op == 0x13)
                require(v < vars.size() && ins.operand == vars.begin()[v++], "invalid dictionary mutation slot");
        }
        require(j == jumps.size() && v == vars.size(), "incomplete dictionary mutation flow");
    }

    void type_spec(uint32_t token, const Pattern& shape) const {
        require((token >> 24) == 27 && spec(token & mask, shape), "invalid dictionary mutation type spec");
    }

    void access(M::Field slot, uint32_t owner, std::string_view name, const Pattern& shape, uint32_t flags,
                std::initializer_list<std::pair<M::Target, size_t>> sites) {
        const auto fid = 0x04000000u | field(owner, name, shape, flags);
        const bool direct = owner != dictionary && owner != entry && owner != span;
        const auto pattern = owner == dictionary ? dictionary_type() :
                             owner == entry ? entry_type() : span_type();
        for (const auto& site : sites) {
            const auto& ins = at(site.first, site.second);
            require(ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d, "invalid dictionary mutation field site");
            if (direct) require(ins.operand == fid, "invalid dictionary mutation direct field");
            else member(ins.operand, pattern, name, shape);
            auto& bound = graph.bodies[site.first].fields.at(site.second);
            require(bound == M::None, "duplicate dictionary mutation field");
            bound = slot;
        }
    }

    void edge(M::Target from, size_t index, M::Target to, const Pattern& owner = {}, const Pattern& shape = {}) {
        const auto& ins = at(from, index);
        const auto* target = graph.bodies[to].fn.method;
        require(target && (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73), "unbound dictionary mutation call");
        if (!owner.empty()) member(ins.operand, owner, target->name, shape);
        else require(ins.operand == target->token, "invalid dictionary mutation call target");
        graph.bodies[from].calls.at(index) = to;
    }

    void generic(M::Target from, size_t index, M::Target to, const Pattern& signature) {
        const auto& ins = at(from, index);
        const auto rid = ins.operand & mask;
        const auto* target = graph.bodies[to].fn.method;
        require(target && ins.op == 0x28 && ins.operand >> 24 == 43 && rid && rid <= tables.count(43) &&
                tables.get(43, rid, 0) == ((target->token & mask) << 1) &&
                match(tables.blob(tables.get(43, rid, 1)), signature), "invalid dictionary mutation method spec");
        graph.bodies[from].calls.at(index) = to;
    }

    void verify_generic_dead(M::Target from, size_t index, const Method& target, const Pattern& signature) const {
        const auto& ins = at(from, index);
        const auto rid = ins.operand & mask;
        require(ins.op == 0x28 && ins.operand >> 24 == 43 && rid && rid <= tables.count(43) &&
                tables.get(43, rid, 0) == ((target.token & mask) << 1) &&
                match(tables.blob(tables.get(43, rid, 1)), signature), "invalid dictionary dead method spec");
    }

    void enum_constant(uint32_t owner, std::string_view name, uint32_t expected, bool byte_enum = false) const {
        const auto lit = field(owner, name, {6, 0x11, owner}, 0x8056u);
        bool found = false;
        for (uint32_t i = 1; i <= tables.count(11); ++i) {
            if (tables.get(11, i, 1) != (lit << 2)) continue;
            const auto data = tables.blob(tables.get(11, i, 2));
            const uint32_t width = byte_enum ? 1u : 4u;
            require(!found && tables.get(11, i, 0) == (byte_enum ? 5u : 8u) && data.size == width,
                    "invalid dictionary enum literal");
            uint32_t val = 0;
            for (uint32_t j = 0; j < width; ++j)
                val |= static_cast<uint32_t>(core.image.bytes.at(data.offset + j)) << (8 * j);
            require(val == expected, "wrong dictionary enum literal");
            found = true;
        }
        require(found, "missing dictionary enum literal");
    }

    void load_primes(uint32_t field_token) {
        const auto row = field_token & mask;
        require((field_token >> 24) == 4 && row && row <= tables.count(4), "invalid dictionary primes token");
        const auto pd_rid = private_details & mask;
        const auto start = tables.get(2, pd_rid, 4);
        const auto end = pd_rid == tables.count(2) ? tables.count(4) + 1 : tables.get(2, pd_rid + 1, 4);
        require(row >= start && row < end && tables.get(4, row, 0) == 0x133u, "invalid dictionary primes owner");
        const auto sig = tables.blob(tables.get(4, row, 2));
        bool layout = false;
        constexpr uint32_t size = 288;
        for (uint32_t n = 1; n <= tables.count(15); ++n) {
            if (tables.get(15, n, 1) != size) continue;
            const auto td = tables.get(15, n, 2);
            if (!match(sig, {6, 0x11, 0x02000000u | td})) continue;
            require(!layout && (tables.get(2, td, 0) & 0x18u) == 0x10u, "invalid dictionary primes layout");
            layout = true;
        }
        require(layout, "missing dictionary primes layout");
        bool found = false;
        for (uint32_t i = 1; i <= tables.count(29); ++i) {
            if (tables.get(29, i, 1) != row) continue;
            const auto payload = core.pe.map_payload_rva(tables.get(29, i, 0), tables.offset(29, i, 0),
                                                         "invalid dictionary primes RVA");
            require(!found && payload.size >= size, "truncated dictionary primes payload");
            graph.primes.resize(size / 4);
            for (size_t k = 0; k < graph.primes.size(); ++k) {
                const auto off = payload.offset + k * 4;
                const uint32_t raw_word = static_cast<uint32_t>(core.image.bytes[off]) |
                    (static_cast<uint32_t>(core.image.bytes[off + 1]) << 8) |
                    (static_cast<uint32_t>(core.image.bytes[off + 2]) << 16) |
                    (static_cast<uint32_t>(core.image.bytes[off + 3]) << 24);
                graph.primes[k] = interp::signed_bits(raw_word);
            }
            found = true;
        }
        require(found && graph.primes.size() == 72, "missing dictionary primes RVA");
    }

    void bind_shared(const typed::DictionaryLookup& lookup) {
        graph.bodies[M::LookupValueType].fn.method = lookup.bodies[typed::DictionaryLookup::ValueType].fn.method;
        graph.bodies[M::LookupBucket].fn.method = lookup.bodies[typed::DictionaryLookup::Bucket].fn.method;
        graph.bodies[M::LookupDefaultComparer].fn.method =
            lookup.bodies[typed::DictionaryLookup::DefaultComparer].fn.method;
        graph.bodies[M::LookupEqual].fn.method = lookup.bodies[typed::DictionaryLookup::Equal].fn.method;
        graph.bodies[M::LookupIntHash].fn.method = lookup.bodies[typed::DictionaryLookup::IntHash].fn.method;
        graph.bodies[M::LookupConcurrent].fn.method = lookup.bodies[typed::DictionaryLookup::Concurrent].fn.method;
        graph.bodies[M::Resource].fn.method = lookup.bodies[typed::DictionaryLookup::Resource].fn.method;
        graph.bodies[M::Format].fn.method = lookup.bodies[typed::DictionaryLookup::Format].fn.method;

        bind(M::ObjectCtor, method(object, ".ctor", {0x20,0,1}, 0x1886u), 0, {0x2a});
        bind(M::FromHandle, method(type, "GetTypeFromHandle", {0,1,0x12,type,0x11,handle}, 0x96u),
             1, {0x0f,0x7b,0x2a});
        require(at(M::FromHandle, 0).operand == 0, "invalid dictionary handle arg");
        access(M::RuntimeClass, handle, "m_type", {6,0x12,runtime_type}, 3, {{M::FromHandle,1}});
        bind(M::TypeEqual, method(type, "op_Equality", {0,2,2,0x12,type,0x12,type}, 0x896u), 2,
             {2,3,0x33,0x17,0x2a,2,0x2c,3,0x2c,2,0x75,0x2d,3,0x75,0x2c,0x16,0x2a,2,3,0x6f,0x2a});
        check_flow(M::TypeEqual, {5,15,15,15,17});
        const auto& type_eq = method(type, "Equals", {0x20,1,2,0x12,type}, 0x1c6u);
        require(at(M::TypeEqual, 10).operand == runtime_type && at(M::TypeEqual, 13).operand == runtime_type &&
                at(M::TypeEqual, 19).operand == type_eq.token, "invalid dictionary type equality");
    }

    void bind_services() {
        const auto field_handle = resolve_type("System.RuntimeFieldHandle");
        graph.bodies[M::CreateSpan].fn.method = &method(runtime_helpers, "CreateSpan",
            {0x10,1,1,0x15,0x11,span,1,0x1e,0,0x11,field_handle}, 0x96u);
        graph.bodies[M::UnsafeAdd].fn.method = &method(unsafe, "Add",
            {0x10,1,2,0x10,0x1e,0,0x10,0x1e,0,0x18}, 0x96u, 0x100u);
        graph.bodies[M::IsRefOrContains].fn.method = &method(runtime_helpers, "IsReferenceOrContainsReferences",
            {0x10,1,0,2}, 0x96u);
        graph.bodies[M::MathSqrt].fn.method = &internal_call(math, "Sqrt", {0,1,0x0d,0x0d});
        graph.bodies[M::GetMethodTable].fn.method = &method(runtime_helpers, "GetMethodTable",
            {0,1,0x0f,0x11,table,0x1c}, 0x93u);
        graph.bodies[M::UnsafeAs].fn.method = &method(unsafe, "As", {0x10,1,1,0x1e,0,0x1c}, 0x96u, 0x100u);
        graph.bodies[M::UnsafeAddByteOffset].fn.method = &method(unsafe, "AddByteOffset",
            {0x10,1,2,0x10,0x1e,0,0x10,0x1e,0,0x19}, 0x96u, 0x100u);
        graph.bodies[M::ClearWithoutRefs].fn.method = &method(span_helpers, "ClearWithoutReferences",
            {0,2,1,0x10,5,0x19}, 0x96u);
        graph.bodies[M::Memmove].fn.method = &method(span_helpers, "Memmove",
            {0,3,1,0x10,5,0x10,5,0x19}, 0x93u);
        graph.bodies[M::NewArgException].fn.method = &method(arg_error, ".ctor", {0x20,1,1,0x0e}, 0x1886u);
        graph.bodies[M::NewOutOfRange].fn.method = &method(range_error, ".ctor", {0x20,1,1,0x0e}, 0x1886u);
    }

    uint32_t resolve_type(std::string_view name) const {
        const auto& t = core.tables;
        const auto dot = name.rfind('.');
        const std::string_view ns = dot == std::string_view::npos ? std::string_view{} : name.substr(0, dot);
        const std::string_view leaf = dot == std::string_view::npos ? name : name.substr(dot + 1);
        for (uint32_t i = 1; i <= t.count(2); ++i) {
            if (t.string(t.get(2, i, 1)) == leaf && t.string(t.get(2, i, 2)) == ns) return 0x02000000u | i;
        }
        throw ParseError{4, 0, "missing dictionary mutation type"};
    }

    void bind_errors() {
        bind(M::ArgumentName, method(helper, "GetArgumentName", {0,1,0x0e,0x11,argument}, 0x91u), 1, {});
        bind(M::ThrowOutOfRange, method(helper, "ThrowArgumentOutOfRangeException", {0,1,1,0x11,argument}, 0x93u),
             1, {2,0x28,0x73,0x7a});
        edge(M::ThrowOutOfRange, 1, M::ArgumentName);
        edge(M::ThrowOutOfRange, 2, M::NewOutOfRange);

        field(argument, "value__", {6,8}, 0x606u);
        enum_constant(argument, "capacity", 22, false);
        require(22u < at(M::ArgumentName, 1).targets.size(), "invalid capacity argument index");

        field(behavior, "value__", {6,5}, 0x606u);
        enum_constant(behavior, "None", 0, true);
        enum_constant(behavior, "OverwriteExisting", 1, true);
        enum_constant(behavior, "ThrowOnExisting", 2, true);

        bind(M::DuplicateText, method(resources, "get_Argument_AddingDuplicateWithKey", {0,0,0x0e}, 0x893u),
             1, {0x72,0x28,0x2a});
        edge(M::DuplicateText, 1, M::Resource);
        bind(M::OverflowText, method(resources, "get_Arg_HTCapacityOverflow", {0,0,0x0e}, 0x893u),
             1, {0x72,0x28,0x2a});
        edge(M::OverflowText, 1, M::Resource);
        bind(M::GetDuplicate, method(helper, "GetAddingDuplicateWithKeyArgumentException",
             {0,1,0x12,arg_error,0x1c}, 0x91u), 2, {0x28,2,0x28,0x73,0x2a});
        edge(M::GetDuplicate, 0, M::DuplicateText);
        edge(M::GetDuplicate, 2, M::Format);
        edge(M::GetDuplicate, 3, M::NewArgException);
        bind(M::ThrowDuplicate, method(helper, "ThrowAddingDuplicateWithKeyArgumentException",
             {0x10,1,1,1,0x1e,0}, 0x93u), 1, {2,0x8c,0x28,0x7a});
        type_spec(at(M::ThrowDuplicate, 1).operand, {0x1e,0});
        edge(M::ThrowDuplicate, 2, M::GetDuplicate);
    }

    void bind_primes() {
        bind(M::SpanLength, method(span, "get_Length", {0x20,0,8}, 0x886u), 1, {2,0x7b,0x2a});
        bind(M::SpanItem, method(span, "get_Item", {0x20,1,0x1f,in_attr,0x10,0x13,0,8}, 0x886u, 0x100u), 2,
             {3,2,0x7b,0x37,0x28,2,0x7b,3,0xe0,0x28,0x2a});
        check_flow(M::SpanItem, {5});
        const auto& idx_err = method(helper, "ThrowIndexOutOfRangeException", {0,0,1}, 0x93u);
        require(at(M::SpanItem, 4).operand == idx_err.token, "invalid span index guard");
        generic(M::SpanItem, 9, M::UnsafeAdd, {0x0a,1,0x13,0});
        access(M::SpanLengthField, span, "_length", {6,8}, 0x21u, {{M::SpanLength,1},{M::SpanItem,2}});
        access(M::SpanRef, span, "_reference", {6,0x10,0x13,0}, 0x23u, {{M::SpanItem,6}});

        bind(M::Primes, method(helpers, "get_Primes", {0,0,0x15,0x11,span,1,8}, 0x893u), 1, {0xd0,0x28,0x2a});
        load_primes(at(M::Primes, 0).operand);
        generic(M::Primes, 1, M::CreateSpan, {0x0a,1,8});

        bind(M::IsPrime, method(helpers, "IsPrime", {0,1,2,8}, 0x96u), 2,
             {2,0x17,0x5f,0x2c,2,0x6c,0x28,0x69,0xa,0x19,0xb,0x2b,2,7,0x5d,0x2d,0x16,0x2a,
              7,0x18,0x58,0xb,7,6,0x31,0x17,0x2a,2,0x18,0xfe01,0x2a}, {7,2,8,8});
        check_flow(M::IsPrime, {27,22,18,12});
        edge(M::IsPrime, 6, M::MathSqrt);

        bind(M::GetPrime, method(helpers, "GetPrime", {0,1,8,8}, 0x96u), 2,
             {2,0x16,0x2f,0x28,0x73,0x7a,0x28,0xa,0x16,0xb,0x2b,0x12,7,0x28,0x4a,0xc,8,2,0x32,8,0x2a,
              7,0x17,0x58,0xb,7,0x12,0x28,0x32,2,0x17,0x60,0xd,0x2b,9,0x28,0x2c,9,0x17,0x59,0x1f,0x5d,
              0x2c,9,0x2a,9,0x18,0x58,0xd,9,0x20,0x32,2,0x2a},
             {7,4,0x15,0x11,span,1,8,8,8,8});
        check_flow(M::GetPrime, {6,25,21,11,49,45,45,34}, {0,0});
        require(at(M::GetPrime, 40).operand == 101 && at(M::GetPrime, 50).operand == 2147483647u,
                "invalid dictionary prime loop bounds");
        edge(M::GetPrime, 3, M::OverflowText);
        edge(M::GetPrime, 4, M::NewArgException);
        edge(M::GetPrime, 6, M::Primes);
        edge(M::GetPrime, 13, M::SpanItem, int_span_type(), {0x20,1,0x1f,in_attr,0x10,0x13,0,8});
        edge(M::GetPrime, 27, M::SpanLength, int_span_type(), {0x20,0,8});
        edge(M::GetPrime, 35, M::IsPrime);

        bind(M::ExpandPrime, method(helpers, "ExpandPrime", {0,1,8,8}, 0x96u), 2,
             {0x18,2,0x5a,0xa,6,0x20,0x36,0x20,2,0x31,0x20,0x2a,6,0x28,0x2a}, {7,1,8});
        check_flow(M::ExpandPrime, {12,12});
        require(at(M::ExpandPrime, 5).operand == 2147483587u && at(M::ExpandPrime, 7).operand == 2147483587u &&
                at(M::ExpandPrime, 10).operand == 2147483587u, "invalid dictionary max prime");
        edge(M::ExpandPrime, 13, M::GetPrime);

        bind(M::FastModMult, method(helpers, "GetFastModMultiplier", {0,1,0x0b,9}, 0x96u), 2,
             {0x15,0x6a,2,0x6e,0x5c,0x17,0x6a,0x58,0x2a});
    }

    void bind_array_ops() {
        bind(M::MtContainsGc, method(table, "get_ContainsGCPointers", {0x20,0,2}, 0x886u), 2,
             {2,0x7b,0x20,0x5f,0x16,0xfe03,0x2a});
        require(at(M::MtContainsGc, 2).operand == 0x01000000u, "invalid GC flag mask");
        bind(M::MtAreSame, method(table, "AreSameType", {0,2,2,0x0f,0x11,table,0x0f,0x11,table}, 0x93u),
             2, {2,3,0xfe01,0x2a});
        bind(M::MtIsSzArray, method(table, "get_IsSzArray", {0x20,0,2}, 0x886u, 0x100u), 2,
             {2,0x7b,0x19,0x20,0x5a,0xfe01,0x2a});
        require(at(M::MtIsSzArray, 3).operand == 8u, "invalid SZArray pointer width");

        bind(M::NativeLength, method(array, "get_NativeLength", {0x20,0,0x19}, 0x883u), 1,
             {2,0x28,0x7b,0xe0,0x2a});
        generic(M::NativeLength, 1, M::UnsafeAs, {0x0a,1,0x12,raw_array});

        bind(M::ArrayDataRef, method(marshal, "GetArrayDataReference", {0,1,0x10,5,0x12,array}, 0x96u, 0x100u), 3,
             {2,0x28,0x7c,2,0x28,0x7b,0xe0,0x18,0xfe1c,0x5a,0xd3,0x59,0x28,0x2a});
        require(at(M::ArrayDataRef, 8).operand == intptr, "invalid array header pointer size");
        generic(M::ArrayDataRef, 1, M::UnsafeAs, {0x0a,1,0x12,raw});
        edge(M::ArrayDataRef, 4, M::GetMethodTable);
        generic(M::ArrayDataRef, 12, M::UnsafeAddByteOffset, {0x0a,1,5});

        const auto& null_arg = method(helper, "ThrowArgumentNullException", {0,1,1,0x11,argument}, 0x93u);
        const auto& idx_err = method(helper, "ThrowIndexOutOfRangeException", {0,0,1}, 0x93u);
        const auto& unsafe_as2 = method(unsafe, "As", {0x10,2,1,0x10,0x1e,1,0x10,0x1e,0}, 0x96u, 0x100u);
        const auto& unsafe_add_i4 = method(unsafe, "Add", {0x10,1,2,0x10,0x1e,0,0x10,0x1e,0,8}, 0x96u, 0x100u);
        const auto& clear_refs = method(span_helpers, "ClearWithReferences", {0,2,1,0x10,0x18,0x19}, 0x96u);
        const auto& bulk_move = method(buffer, "BulkMoveWithWriteBarrier", {0,3,1,0x10,5,0x10,5,0x19}, 0x93u);
        const auto& md_rank = method(table, "get_MultiDimensionalArrayRank", {0x20,0,8}, 0x886u, 0x100u);
        const auto& lower = method(array, "GetLowerBound", {0x20,1,8,8}, 0x86u);
        const auto& copy_impl = method(array, "CopyImpl", {0,6,1,0x12,array,8,0x12,array,8,8,2}, 0x91u);

        bind(M::ArrayClear1, method(array, "Clear", {0,1,1,0x12,array}, 0x96u), 3,
             {2,0x2d,0x18,0x28,2,0x28,0x25,0x7b,0xe0,2,0x6f,0x5a,0xa,2,0x28,0xb,0x28,0x2d,
              7,6,0x28,0x2a,7,0x28,6,0x20,0xd3,0x5c,0x28,0x2a}, {7,2,0x19,0x10,5});
        check_flow(M::ArrayClear1, {4,22});
        require(at(M::ArrayClear1, 3).operand == null_arg.token && at(M::ArrayClear1, 25).operand == 8u &&
                at(M::ArrayClear1, 28).operand == clear_refs.token, "invalid Array.Clear(1) guards");
        verify_generic_dead(M::ArrayClear1, 23, unsafe_as2, {0x0a,2,5,0x18});
        edge(M::ArrayClear1, 5, M::GetMethodTable);
        edge(M::ArrayClear1, 10, M::NativeLength);
        edge(M::ArrayClear1, 14, M::ArrayDataRef);
        edge(M::ArrayClear1, 16, M::MtContainsGc);
        edge(M::ArrayClear1, 20, M::ClearWithoutRefs);

        bind(M::ArrayClear3, method(array, "Clear", {0,3,1,0x12,array,8,8}, 0x96u), 3,
             {2,0x2d,0x18,0x28,2,0x28,0x7c,0xa,0x16,0xb,2,0x28,0xc,8,0x28,0x2d,8,0x28,0x13,6,0x28,
              0x11,0x28,0x4a,0xb,6,0x1e,0x11,0x5a,0x28,0xa,3,7,0x59,0xd,3,7,0x32,9,0x16,0x32,4,0x16,
              0x32,9,4,0x58,0xe0,2,0x6f,0x36,0x28,8,0x7b,0xe0,0x13,6,9,0xe0,0x11,0x5a,0x28,0x13,4,
              0xe0,0x11,0x5a,0x13,8,0x28,0x2c,0x11,0x28,0x11,0x20,0xe0,0x5c,0x28,0x2a,0x11,0x11,0x28,0x2a},
             {7,8,0x10,5,8,0x0f,0x11,table,8,0x19,0x10,5,0x19,8});
        check_flow(M::ArrayClear3, {4,31,51,51,51,52,79}, {7,7,7,4,4,5,4,6,5,6,5,6});
        require(at(M::ArrayClear3, 3).operand == null_arg.token &&
                at(M::ArrayClear3, 17).operand == md_rank.token &&
                at(M::ArrayClear3, 51).operand == idx_err.token &&
                at(M::ArrayClear3, 74).operand == 8u &&
                at(M::ArrayClear3, 77).operand == clear_refs.token, "invalid Array.Clear(3) guards");
        verify_generic_dead(M::ArrayClear3, 20, unsafe_as2, {0x0a,2,5,8});
        verify_generic_dead(M::ArrayClear3, 22, unsafe_add_i4, {0x0a,1,8});
        verify_generic_dead(M::ArrayClear3, 29, unsafe_add_i4, {0x0a,1,5});
        verify_generic_dead(M::ArrayClear3, 72, unsafe_as2, {0x0a,2,5,0x18});
        generic(M::ArrayClear3, 5, M::UnsafeAs, {0x0a,1,0x12,raw_array});
        edge(M::ArrayClear3, 11, M::GetMethodTable);
        edge(M::ArrayClear3, 14, M::MtIsSzArray);
        edge(M::ArrayClear3, 49, M::NativeLength);
        generic(M::ArrayClear3, 61, M::UnsafeAddByteOffset, {0x0a,1,5});
        edge(M::ArrayClear3, 69, M::MtContainsGc);
        edge(M::ArrayClear3, 81, M::ClearWithoutRefs);

        bind(M::ArrayCopy3, method(array, "Copy", {0,3,1,0x12,array,0x12,array,8}, 0x96u), 4,
             {2,0x2c,3,0x2c,2,0x28,0xa,6,3,0x28,0x28,0x2c,6,0x28,0x2c,4,0xe0,2,0x6f,0x35,4,0xe0,3,
              0x6f,0x35,4,0xe0,6,0x7b,0xe0,0x5a,0xb,2,0x28,0x7c,0xc,3,0x28,0x7c,0xd,6,0x28,0x2c,9,
              8,7,0x28,0x2a,9,8,7,0x28,0x2a,2,2,0x2d,0x16,0x2b,2,0x16,0x28,3,3,0x2d,0x16,0x2b,3,
              0x16,0x28,4,0x16,0x28,0x2a},
             {7,4,0x0f,0x11,table,0x19,0x10,5,0x10,5});
        check_flow(M::ArrayCopy3, {53,53,53,53,53,53,48,58,61,66,69});
        require(at(M::ArrayCopy3, 46).operand == bulk_move.token &&
                at(M::ArrayCopy3, 60).operand == lower.token &&
                at(M::ArrayCopy3, 68).operand == lower.token &&
                at(M::ArrayCopy3, 71).operand == copy_impl.token, "invalid Array.Copy(3) guards");
        edge(M::ArrayCopy3, 5, M::GetMethodTable);
        edge(M::ArrayCopy3, 9, M::GetMethodTable);
        edge(M::ArrayCopy3, 10, M::MtAreSame);
        edge(M::ArrayCopy3, 13, M::MtIsSzArray);
        edge(M::ArrayCopy3, 18, M::NativeLength);
        edge(M::ArrayCopy3, 23, M::NativeLength);
        generic(M::ArrayCopy3, 33, M::UnsafeAs, {0x0a,1,0x12,raw_array});
        generic(M::ArrayCopy3, 37, M::UnsafeAs, {0x0a,1,0x12,raw_array});
        edge(M::ArrayCopy3, 41, M::MtContainsGc);
        edge(M::ArrayCopy3, 51, M::Memmove);

        access(M::RawDataField, raw, "Data", {6,5}, 6, {{M::ArrayDataRef,2}});
        access(M::RawArrayLength, raw_array, "Length", {6,9}, 6, {{M::NativeLength,2}});
        access(M::RawArrayData, raw_array, "Data", {6,5}, 6,
               {{M::ArrayClear3,6},{M::ArrayCopy3,34},{M::ArrayCopy3,38}});
        access(M::MtComponentSize, table, "ComponentSize", {6,7}, 6,
               {{M::ArrayClear1,7},{M::ArrayClear3,53},{M::ArrayCopy3,28}});
        access(M::MtFlags, table, "Flags", {6,9}, 1, {{M::MtContainsGc,1}});
        access(M::MtBaseSize, table, "BaseSize", {6,9}, 6, {{M::ArrayDataRef,5},{M::MtIsSzArray,1}});
    }

    void bind_dictionary() {
        const Pattern ctor2_sig{0x20,2,1,8,0x15,0x12,contract,1,0x13,0};
        const Pattern init_sig{0x20,1,8,8};
        const Pattern insert_sig{0x20,3,2,0x13,0,0x13,1,0x11,behavior};
        const Pattern resize0_sig{0x20,0,1};
        const Pattern resize2_sig{0x20,2,1,8,2};
        const Pattern copy_sig{0x20,2,1,0x1d,0x15,0x11,entry,2,0x13,0,0x13,1,8};
        const Pattern count_sig{0x20,0,8};
        const Pattern bucket_sig{0x20,1,0x10,8,9};
        const Pattern def_get_sig{0,0,0x15,0x12,comparer,1,0x13,0};
        const Pattern eq_sig{0x20,2,2,0x13,0,0x13,0};
        const Pattern hash_sig{0x20,1,8,0x13,0};

        bind(M::CtorEmpty, method(dictionary, ".ctor", {0x20,0,1}, 0x1886u), 3, {2,0x16,0x14,0x28,0x2a});
        bind(M::CtorCapacity, method(dictionary, ".ctor", {0x20,1,1,8}, 0x1886u), 3, {2,3,0x14,0x28,0x2a});
        bind(M::CtorComparer, method(dictionary, ".ctor", {0x20,1,1,0x15,0x12,contract,1,0x13,0}, 0x1886u),
             3, {2,0x16,3,0x28,0x2a});
        bind(M::CtorCapComparer, method(dictionary, ".ctor", ctor2_sig, 0x1886u), 3,
             {2,0x28,3,0x16,0x2f,0x1f,0x28,3,0x16,0x31,2,3,0x28,0x26,0xd0,0x28,0x28,0x2d,2,4,0x25,
              0x2d,0x26,0x28,0x7d,0xd0,0x28,0xd0,0x28,0x28,0x2c,2,0x7b,0x28,0xa,6,0x2c,2,6,0x74,
              0x7d,0x2a,4,0x2c,4,0x28,0x2e,2,4,0x7d,0x2a},
             {7,1,0x15,0x12,contract,1,0x0e});
        check_flow(M::CtorCapComparer, {7,14,42,24,50,50,50,50});
        require(at(M::CtorCapComparer, 5).operand == 22u && at(M::CtorCapComparer, 27).operand == string_type,
                "invalid dictionary ctor constants");
        type_spec(at(M::CtorCapComparer, 14).operand, {0x13,0});
        type_spec(at(M::CtorCapComparer, 25).operand, {0x13,0});
        type_spec(at(M::CtorCapComparer, 39).operand, contract_of(0));
        const auto& str_cmp = method(non_random, "GetStringComparer", {0,1,0x15,0x12,contract,1,0x0e,0x1c}, 0x96u);
        require(at(M::CtorCapComparer, 33).operand == str_cmp.token, "invalid string comparer helper");

        bind(M::Count, method(dictionary, "get_Count", count_sig, 0x9e6u), 2, {2,0x7b,2,0x7b,0x59,0x2a});
        bind(M::Capacity, method(dictionary, "get_Capacity", count_sig, 0x886u), 2,
             {2,0x7b,0x25,0x2d,0x26,0x16,0x2a,0x8e,0x69,0x2a});
        check_flow(M::Capacity, {7});
        bind(M::GetComparer, method(dictionary, "get_Comparer", {0x20,0,0x15,0x12,contract,1,0x13,0}, 0x886u), 2,
             {0xd0,0x28,0xd0,0x28,0x28,0x2c,2,0x7b,0x74,0x28,0x74,0x2a,2,0x7b,0x25,0x2d,0x26,0x28,0x2a});
        check_flow(M::GetComparer, {12,18});
        type_spec(at(M::GetComparer, 0).operand, {0x13,0});
        require(at(M::GetComparer, 2).operand == string_type, "invalid comparer string type");
        type_spec(at(M::GetComparer, 8).operand, {0x15,0x12,contract,1,0x0e});
        type_spec(at(M::GetComparer, 10).operand, contract_of(0));
        const auto& unwrap_str = method(internal_string, "GetUnderlyingEqualityComparer",
            {0,1,0x15,0x12,contract,1,0x0e,0x15,0x12,contract,1,0x0e}, 0x93u);
        require(at(M::GetComparer, 9).operand == unwrap_str.token, "invalid underlying string comparer");

        bind(M::Add, method(dictionary, "Add", {0x20,2,1,0x13,0,0x13,1}, 0x1e6u), 4,
             {2,3,4,0x18,0x28,0x26,0x2a});
        bind(M::SetItem, method(dictionary, "set_Item", {0x20,2,1,0x13,0,0x13,1}, 0x9e6u), 4,
             {2,3,4,0x17,0x28,0x26,0x2a});
        bind(M::TryAdd, method(dictionary, "TryAdd", {0x20,2,2,0x13,0,0x13,1}, 0x86u), 4,
             {2,3,4,0x16,0x28,0x2a});

        bind(M::Clear, method(dictionary, "Clear", {0x20,0,1}, 0x1e6u), 3,
             {2,0x7b,0xa,6,0x16,0x31,2,0x7b,0x28,2,0x16,0x7d,2,0x15,0x7d,2,0x16,0x7d,2,0x7b,0x16,6,0x28,0x2a},
             {7,1,8});
        check_flow(M::Clear, {23});

        bind(M::Initialize, method(dictionary, "Initialize", init_sig, 0x81u), 2,
             {3,0x28,0xa,6,0x8d,0xb,6,0x8d,0xc,2,0x15,0x7d,2,6,0x28,0x7d,2,7,0x7d,2,8,0x7d,6,0x2a},
             {7,3,8,0x1d,8,0x1d,0x15,0x11,entry,2,0x13,0,0x13,1});
        require(at(M::Initialize, 4).operand == graph.integer, "invalid dictionary bucket element");
        type_spec(at(M::Initialize, 7).operand, entry_type());
        graph.entry_spec = at(M::Initialize, 7).operand;

        bind(M::Resize, method(dictionary, "Resize", resize0_sig, 0x81u), 3,
             {2,2,0x7b,0x28,0x16,0x28,0x2a});
        bind(M::ResizeFull, method(dictionary, "Resize", resize2_sig, 0x81u), 4,
             {3,0x8d,0xa,2,0x7b,0xb,2,0x7b,6,7,0x28,0xd0,0x28,0x28,0x16,0xfe01,4,0x5f,0x2c,2,2,0x7b,
              0x74,0x6f,0x74,0x25,0xd,0x7d,9,0xc,0x16,0x13,0x2b,6,0x11,0x8f,0x7b,0x15,0x32,6,0x11,
              0x8f,8,6,0x11,0x8f,0x7b,0x6f,0x7d,0x11,0x17,0x58,0x13,0x11,7,0x32,2,3,0x8d,0x7d,2,3,
              0x28,0x7d,0x16,0x13,0x2b,6,0x11,0x8f,0x7b,0x15,0x32,2,6,0x11,0x8f,0x7b,0x28,0x13,6,
              0x11,0x8f,0x11,0x4a,0x17,0x59,0x7d,0x11,0x11,0x17,0x58,0x54,0x11,0x17,0x58,0x13,0x11,
              7,0x32,2,6,0x7d,0x2a},
             {7,7,0x1d,0x15,0x11,entry,2,0x13,0,0x13,1,8,0x15,0x12,contract,1,0x13,0,
              0x15,0x12,contract,1,0x13,0,8,8,0x10,8});
        check_flow(M::ResizeFull, {56,53,49,33,97,93,67},
                   {4,4,4,4,4,4,4,5,5,5,6,5,6,6,5,5,5,5});
        for (size_t i : {1,35,41,45,69,76,82}) type_spec(at(M::ResizeFull, i).operand, entry_type());
        type_spec(at(M::ResizeFull, 11).operand, {0x13,0});
        type_spec(at(M::ResizeFull, 24).operand, contract_of(0));
        const auto& rand_cmp = method(non_random, "GetRandomizedEqualityComparer",
            {0x20,0,0x12,resolve_type("System.Collections.Generic.RandomizedStringEqualityComparer")}, 0x3c3u);
        require(at(M::ResizeFull, 22).operand == non_random &&
                at(M::ResizeFull, 23).operand == rand_cmp.token &&
                at(M::ResizeFull, 58).operand == graph.integer, "invalid dictionary resize guards");
        member(at(M::ResizeFull, 47).operand, contract_of(0), "GetHashCode", hash_sig);

        bind(M::TryInsert, method(dictionary, "TryInsert", insert_sig, 0x81u), 4,
             {3,0x8c,0x2d,0x1a,0x28,2,0x7b,0x2d,2,0x16,0x28,0x26,2,0x7b,0xa,2,0x7b,0xb,0xd0,0x28,
              0x28,0x2c,7,0x2c,7,3,0x6f,0x2b,0x0f,0x6f,0xc,0x16,0xd,2,8,0x28,0x13,0x11,0x4a,0x17,
              0x59,0x13,0xd0,0x28,0x28,0x39,7,0x3a,0x2b,6,0x11,0x8f,0x7b,8,0x33,0x28,6,0x11,0x8f,
              0x7b,3,0x6f,0x2c,5,0x17,0x33,6,0x11,0x8f,4,0x7d,0x17,0x2a,5,0x18,0x33,3,0x28,0x16,
              0x2a,6,0x11,0x8f,0x7b,0x13,9,0x17,0x58,0xd,9,6,0x8e,0x69,0x36,0x28,0x11,6,0x8e,0x69,
              0x37,0x2b,6,0x11,0x8f,0x7b,8,0x33,7,6,0x11,0x8f,0x7b,3,0x6f,0x2c,5,0x17,0x33,6,0x11,
              0x8f,4,0x7d,0x17,0x2a,5,0x18,0x33,3,0x28,0x16,0x2a,6,0x11,0x8f,0x7b,0x13,9,0x17,0x58,
              0xd,9,6,0x8e,0x69,0x36,0x28,0x11,6,0x8e,0x69,0x37,2,0x7b,0x16,0x31,2,0x7b,0x13,2,
              0x1f,6,2,0x7b,0x8f,0x7b,0x59,0x7d,2,2,0x7b,0x17,0x59,0x7d,0x2b,2,0x7b,0x13,0x11,6,
              0x8e,0x69,0x33,2,0x28,2,8,0x28,0x13,0x11,0x13,2,0x11,0x17,0x58,0x7d,2,0x7b,0xa,6,
              0x11,0x8f,0x25,8,0x7d,0x25,0x11,0x4a,0x17,0x59,0x7d,0x25,3,0x7d,4,0x7d,0x11,0x11,
              0x17,0x58,0x54,2,2,0x7b,0x17,0x58,0x7d,0xd0,0x28,0x28,0x2d,9,0x1f,0x36,7,0x75,0x2c,
              2,6,0x8e,0x69,0x17,0x28,0x17,0x2a},
             {7,8,0x1d,0x15,0x11,entry,2,0x13,0,0x13,1,0x15,0x12,contract,1,0x13,0,9,9,0x10,8,8,8,8});
        check_flow(M::TryInsert,
                   {5,12,24,28,30,147,147,95,80,80,73,78,95,49,152,132,132,125,130,147,101,175,199,189,243,243,243},
                   {1,4,4,5,5,5,5,5,5,5,5,5,5,5,5,5,6,7,7,4,7,6,7,6,4,4,6});
        const auto& null_arg = method(helper, "ThrowArgumentNullException", {0,1,1,0x11,argument}, 0x93u);
        const auto& obj_hash = method(object, "GetHashCode", {0x20,0,8}, 0x1c6u);
        require(at(M::TryInsert, 4).operand == null_arg.token &&
                at(M::TryInsert, 29).operand == obj_hash.token &&
                at(M::TryInsert, 160).operand == static_cast<uint32_t>(-3) &&
                at(M::TryInsert, 232).operand == 100u &&
                at(M::TryInsert, 235).operand == non_random, "invalid dictionary TryInsert guards");
        for (size_t i : {1,18,42,227}) type_spec(at(M::TryInsert, i).operand, {0x13,0});
        type_spec(at(M::TryInsert, 29).constraint, {0x13,0});
        for (size_t i : {51,58,68,82,103,110,120,134,164,201}) type_spec(at(M::TryInsert, i).operand, entry_type());
        member(at(M::TryInsert, 26).operand, contract_of(0), "GetHashCode", hash_sig);
        member(at(M::TryInsert, 113).operand, contract_of(0), "Equals", eq_sig);

        const Pattern rem_locals{7,8,9,0x15,0x12,contract,1,0x13,0,9,0x10,8,
            0x1d,0x15,0x11,entry,2,0x13,0,0x13,1,8,8,0x10,0x15,0x11,entry,2,0x13,0,0x13,1};
        bind(M::Remove, method(dictionary, "Remove", {0x20,1,2,0x13,0}, 0x1e6u), 3,
             {3,0x8c,0x2d,0x1a,0x28,2,0x7b,0x39,0x16,0xa,2,0x7b,0xb,0xd0,0x28,0x28,0x2c,7,0x2c,7,3,
              0x6f,0x2b,0x0f,0x6f,0xc,2,8,0x28,0xd,2,0x7b,0x13,0x15,0x13,9,0x4a,0x17,0x59,0x13,0x38,
              0x11,0x11,0x8f,0x13,0x11,0x7b,8,0x40,0xd0,0x28,0x28,0x2c,7,0x2c,7,0x11,0x7b,3,0x6f,
              0x2b,0x28,0x11,0x7b,3,0x6f,0x2c,0x11,0x16,0x2f,9,0x11,0x7b,0x17,0x58,0x54,0x2b,0x11,
              0x11,0x8f,0x11,0x7b,0x7d,0x11,0x1f,2,0x7b,0x59,0x7d,0x28,0x2c,0x11,0x7c,0xfe15,0x28,
              0x2c,0x11,0x7c,0xfe15,2,0x11,0x7d,2,2,0x7b,0x17,0x58,0x7d,0x17,0x2a,0x11,0x13,0x11,
              0x7b,0x13,6,0x17,0x58,0xa,6,0x11,0x8e,0x69,0x36,0x28,0x11,0x16,0x3c,0x16,0x2a},
             rem_locals);
        check_flow(M::Remove, {5,128,19,23,25,125,110,55,61,66,110,77,83,94,99,125,41},
                   {1,4,5,6,4,6,7,7,7,7,5,7,4,5,7,7,7,7,6,6,5,7,6,4,6});
        require(at(M::Remove, 4).operand == null_arg.token && at(M::Remove, 24).operand == obj_hash.token &&
                at(M::Remove, 84).operand == static_cast<uint32_t>(-3), "invalid dictionary Remove(1) guards");
        for (size_t i : {1,13,49,93}) type_spec(at(M::Remove, i).operand, {0x13,0});
        type_spec(at(M::Remove, 24).constraint, {0x13,0});
        type_spec(at(M::Remove, 98).operand, {0x13,1});
        for (size_t i : {43,79}) type_spec(at(M::Remove, i).operand, entry_type());
        member(at(M::Remove, 21).operand, contract_of(0), "GetHashCode", hash_sig);
        member(at(M::Remove, 59).operand, contract_of(0), "Equals", eq_sig);

        bind(M::RemoveOut, method(dictionary, "Remove", {0x20,2,2,0x13,0,0x10,0x13,1}, 0x86u), 3,
             {3,0x8c,0x2d,0x1a,0x28,2,0x7b,0x39,0x16,0xa,2,0x7b,0xb,0xd0,0x28,0x28,0x2c,7,0x2c,7,3,
              0x6f,0x2b,0x0f,0x6f,0xc,2,8,0x28,0xd,2,0x7b,0x13,0x15,0x13,9,0x4a,0x17,0x59,0x13,0x38,
              0x11,0x11,0x8f,0x13,0x11,0x7b,8,0x40,0xd0,0x28,0x28,0x2c,7,0x2c,7,0x11,0x7b,3,0x6f,
              0x2b,0x28,0x11,0x7b,3,0x6f,0x39,0x11,0x16,0x2f,9,0x11,0x7b,0x17,0x58,0x54,0x2b,0x11,
              0x11,0x8f,0x11,0x7b,0x7d,4,0x11,0x7b,0x81,0x11,0x1f,2,0x7b,0x59,0x7d,0x28,0x2c,0x11,
              0x7c,0xfe15,0x28,0x2c,0x11,0x7c,0xfe15,2,0x11,0x7d,2,2,0x7b,0x17,0x58,0x7d,0x17,0x2a,
              0x11,0x13,0x11,0x7b,0x13,6,0x17,0x58,0xa,6,0x11,0x8e,0x69,0x36,0x28,0x11,0x16,0x3c,4,
              0xfe15,0x16,0x2a}, rem_locals);
        check_flow(M::RemoveOut, {5,132,19,23,25,129,114,55,61,66,114,77,83,98,103,129,41},
                   {1,4,5,6,4,6,7,7,7,7,5,7,4,5,7,7,7,7,7,6,6,5,7,6,4,6});
        require(at(M::RemoveOut, 4).operand == null_arg.token && at(M::RemoveOut, 24).operand == obj_hash.token &&
                at(M::RemoveOut, 88).operand == static_cast<uint32_t>(-3), "invalid dictionary Remove(2) guards");
        for (size_t i : {1,13,49,97}) type_spec(at(M::RemoveOut, i).operand, {0x13,0});
        type_spec(at(M::RemoveOut, 24).constraint, {0x13,0});
        for (size_t i : {86,102,133}) type_spec(at(M::RemoveOut, i).operand, {0x13,1});
        for (size_t i : {43,79}) type_spec(at(M::RemoveOut, i).operand, entry_type());
        member(at(M::RemoveOut, 21).operand, contract_of(0), "GetHashCode", hash_sig);
        member(at(M::RemoveOut, 59).operand, contract_of(0), "Equals", eq_sig);

        bind(M::EnsureCapacity, method(dictionary, "EnsureCapacity", {0x20,1,8,8}, 0x86u), 3,
             {3,0x16,0x2f,0x1f,0x28,2,0x7b,0x2c,2,0x7b,0x8e,0x69,0x2b,0x16,0xa,6,3,0x32,6,0x2a,
              2,2,0x7b,0x17,0x58,0x7d,2,0x7b,0x2d,2,3,0x28,0x2a,3,0x28,0xb,2,7,0x16,0x28,7,0x2a},
             {7,2,8,8});
        check_flow(M::EnsureCapacity, {5,13,14,20,33});
        require(at(M::EnsureCapacity, 3).operand == 22u, "invalid EnsureCapacity argument");

        bind(M::TrimExcess, method(dictionary, "TrimExcess", {0x20,0,1}, 0x86u), 2, {2,2,0x28,0x28,0x2a});
        bind(M::TrimExcessCap, method(dictionary, "TrimExcess", {0x20,1,1,8}, 0x86u), 3,
             {3,2,0x28,0x2f,0x1f,0x28,3,0x28,0xa,2,0x7b,0xb,7,0x2c,7,0x8e,0x69,0x2b,0x16,0xc,6,8,
              0x32,0x2a,2,0x7b,0xd,2,2,0x7b,0x17,0x58,0x7d,2,6,0x28,0x26,2,7,9,0x28,0x2a},
             {7,4,8,0x1d,0x15,0x11,entry,2,0x13,0,0x13,1,8,8});
        check_flow(M::TrimExcessCap, {6,18,19,24});
        require(at(M::TrimExcessCap, 4).operand == 22u, "invalid TrimExcess argument");

        bind(M::CopyEntries, method(dictionary, "CopyEntries", copy_sig, 0x81u), 4,
             {2,0x7b,0xa,0x16,0xb,0x16,0xc,0x2b,3,8,0x8f,0x7b,0xd,3,8,0x8f,0x7b,0x15,0x32,6,7,0x8f,
              0x25,3,8,0xa3,0x81,2,9,0x28,0x13,0x11,0x4a,0x17,0x59,0x7d,0x11,7,0x17,0x58,0x54,7,
              0x17,0x58,0xb,8,0x17,0x58,0xc,8,4,0x32,2,7,0x7d,2,0x16,0x7d,0x2a},
             {7,5,0x1d,0x15,0x11,entry,2,0x13,0,0x13,1,8,8,9,0x10,8});
        check_flow(M::CopyEntries, {49,45,8}, {4,4,4});
        for (size_t i : {10,15,21,25,26}) type_spec(at(M::CopyEntries, i).operand, entry_type());

        bind(M::ContainsValue, method(dictionary, "ContainsValue", {0x20,1,2,0x13,1}, 0x86u), 3,
             {2,0x7b,0xa,3,0x8c,0x2d,0x16,0xb,0x2b,6,7,0x8f,0x7b,0x15,0x32,6,7,0x8f,0x7b,0x8c,0x2d,
              0x17,0x2a,7,0x17,0x58,0xb,7,2,0x7b,0x32,0x38,0xd0,0x28,0x28,0x2c,0x16,0xc,0x2b,6,8,
              0x8f,0x7b,0x15,0x32,0x28,6,8,0x8f,0x7b,3,0x6f,0x2c,0x17,0x2a,8,0x17,0x58,0xc,8,2,0x7b,
              0x32,0x2b,0x28,0xd,0x16,0x13,0x2b,6,0x11,0x8f,0x7b,0x15,0x32,9,6,0x11,0x8f,0x7b,3,0x6f,
              0x2c,0x17,0x2a,0x11,0x17,0x58,0x13,0x11,2,0x7b,0x32,0x16,0x2a},
             {7,5,0x1d,0x15,0x11,entry,2,0x13,0,0x13,1,8,8,0x15,0x12,comparer,1,0x13,1,8});
        check_flow(M::ContainsValue, {32,27,23,23,9,93,64,59,55,55,39,93,89,85,85,69}, {4,4,4,4,4,4});
        for (size_t i : {4,19,32}) type_spec(at(M::ContainsValue, i).operand, {0x13,1});
        for (size_t i : {11,17,41,48,71,78}) type_spec(at(M::ContainsValue, i).operand, entry_type());

        // Wire call edges between dictionary methods and helpers.
        for (auto ctor : {M::CtorEmpty, M::CtorCapacity, M::CtorComparer})
            edge(ctor, 3, M::CtorCapComparer, dictionary_type(), ctor2_sig);
        edge(M::CtorCapComparer, 1, M::ObjectCtor);
        edge(M::CtorCapComparer, 6, M::ThrowOutOfRange);
        edge(M::CtorCapComparer, 12, M::Initialize, dictionary_type(), init_sig);
        edge(M::CtorCapComparer, 15, M::FromHandle);
        edge(M::CtorCapComparer, 16, M::LookupValueType);
        edge(M::CtorCapComparer, 23, M::LookupDefaultComparer, comparer_of(0), def_get_sig);
        edge(M::CtorCapComparer, 26, M::FromHandle);
        edge(M::CtorCapComparer, 28, M::FromHandle);
        edge(M::CtorCapComparer, 29, M::TypeEqual);
        edge(M::CtorCapComparer, 45, M::LookupDefaultComparer, comparer_of(0), def_get_sig);

        edge(M::GetComparer, 1, M::FromHandle);
        edge(M::GetComparer, 3, M::FromHandle);
        edge(M::GetComparer, 4, M::TypeEqual);
        edge(M::GetComparer, 17, M::LookupDefaultComparer, comparer_of(0), def_get_sig);

        for (auto mut : {M::Add, M::SetItem, M::TryAdd})
            edge(mut, 4, M::TryInsert, dictionary_type(), insert_sig);

        edge(M::Clear, 8, M::ArrayClear1);
        edge(M::Clear, 22, M::ArrayClear3);

        edge(M::Initialize, 1, M::GetPrime);
        edge(M::Initialize, 14, M::FastModMult);

        edge(M::Resize, 3, M::ExpandPrime);
        edge(M::Resize, 5, M::ResizeFull, dictionary_type(), resize2_sig);

        edge(M::ResizeFull, 10, M::ArrayCopy3);
        edge(M::ResizeFull, 12, M::FromHandle);
        edge(M::ResizeFull, 13, M::LookupValueType);
        edge(M::ResizeFull, 62, M::FastModMult);
        edge(M::ResizeFull, 78, M::LookupBucket, dictionary_type(), bucket_sig);

        edge(M::TryInsert, 10, M::Initialize, dictionary_type(), init_sig);
        for (size_t i : {19,43,228}) edge(M::TryInsert, i, M::FromHandle);
        for (size_t i : {20,44,229}) edge(M::TryInsert, i, M::LookupValueType);
        graph.bodies[M::TryInsert].calls.at(29) = M::LookupIntHash;
        for (size_t i : {35,187}) edge(M::TryInsert, i, M::LookupBucket, dictionary_type(), bucket_sig);
        edge(M::TryInsert, 55, M::LookupDefaultComparer, comparer_of(0), def_get_sig);
        edge(M::TryInsert, 61, M::LookupEqual, comparer_of(0), eq_sig);
        for (size_t i : {77,129}) generic(M::TryInsert, i, M::ThrowDuplicate, {0x0a,1,0x13,0});
        for (size_t i : {94,146}) edge(M::TryInsert, i, M::LookupConcurrent);
        edge(M::TryInsert, 184, M::Resize, dictionary_type(), resize0_sig);
        edge(M::TryInsert, 242, M::ResizeFull, dictionary_type(), resize2_sig);

        for (auto rem : {M::Remove, M::RemoveOut}) {
            const size_t shift = rem == M::RemoveOut ? 4u : 0u;
            for (size_t i : {14,50}) edge(rem, i, M::FromHandle);
            for (size_t i : {15,51}) edge(rem, i, M::LookupValueType);
            graph.bodies[rem].calls.at(24) = M::LookupIntHash;
            edge(rem, 28, M::LookupBucket, dictionary_type(), bucket_sig);
            edge(rem, 61, M::LookupDefaultComparer, comparer_of(0), def_get_sig);
            edge(rem, 65, M::LookupEqual, comparer_of(0), eq_sig);
            generic(rem, 89 + shift, M::IsRefOrContains, {0x0a,1,0x13,0});
            generic(rem, 94 + shift, M::IsRefOrContains, {0x0a,1,0x13,1});
            edge(rem, 124 + shift, M::LookupConcurrent);
        }

        edge(M::EnsureCapacity, 4, M::ThrowOutOfRange);
        edge(M::EnsureCapacity, 31, M::Initialize, dictionary_type(), init_sig);
        edge(M::EnsureCapacity, 34, M::GetPrime);
        edge(M::EnsureCapacity, 39, M::ResizeFull, dictionary_type(), resize2_sig);

        edge(M::TrimExcess, 2, M::Count, dictionary_type(), count_sig);
        edge(M::TrimExcess, 3, M::TrimExcessCap, dictionary_type(), {0x20,1,1,8});
        edge(M::TrimExcessCap, 2, M::Count, dictionary_type(), count_sig);
        edge(M::TrimExcessCap, 5, M::ThrowOutOfRange);
        edge(M::TrimExcessCap, 7, M::GetPrime);
        edge(M::TrimExcessCap, 35, M::Initialize, dictionary_type(), init_sig);
        edge(M::TrimExcessCap, 40, M::CopyEntries, dictionary_type(), copy_sig);
        edge(M::CopyEntries, 29, M::LookupBucket, dictionary_type(), bucket_sig);

        edge(M::ContainsValue, 33, M::FromHandle);
        edge(M::ContainsValue, 34, M::LookupValueType);
        for (size_t i : {45,64}) edge(M::ContainsValue, i, M::LookupDefaultComparer, comparer_of(1), def_get_sig);
        for (size_t i : {51,81}) edge(M::ContainsValue, i, M::LookupEqual, comparer_of(1), eq_sig);

        // Bind all Dictionary<TKey,TValue> and Entry field sites.
        access(M::Buckets, dictionary, "_buckets", {6,0x1d,8}, 1,
               {{M::Clear,7},{M::Initialize,18},{M::ResizeFull,59},{M::TryInsert,6},
                {M::Remove,6},{M::RemoveOut,6},{M::EnsureCapacity,27}});
        access(M::Entries, dictionary, "_entries", {6,0x1d,0x15,0x11,entry,2,0x13,0,0x13,1}, 1,
               {{M::Capacity,1},{M::Clear,19},{M::Initialize,21},{M::ResizeFull,7},{M::ResizeFull,102},
                {M::TryInsert,13},{M::TryInsert,197},{M::Remove,31},{M::RemoveOut,31},
                {M::EnsureCapacity,6},{M::EnsureCapacity,9},{M::TrimExcessCap,10},
                {M::CopyEntries,1},{M::ContainsValue,1}});
        access(M::Multiplier, dictionary, "_fastModMultiplier", {6,0x0b}, 1,
               {{M::Initialize,15},{M::ResizeFull,63}});
        access(M::CountField, dictionary, "_count", {6,8}, 1,
               {{M::Count,1},{M::Clear,1},{M::Clear,11},{M::Resize,2},{M::ResizeFull,4},
                {M::TryInsert,176},{M::TryInsert,195},{M::TrimExcessCap,25},{M::CopyEntries,54},
                {M::ContainsValue,29},{M::ContainsValue,61},{M::ContainsValue,91}});
        access(M::FreeList, dictionary, "_freeList", {6,8}, 1,
               {{M::Clear,14},{M::Initialize,11},{M::TryInsert,157},{M::TryInsert,163},{M::TryInsert,167},
                {M::Remove,86},{M::Remove,101},{M::RemoveOut,90},{M::RemoveOut,105}});
        access(M::FreeCount, dictionary, "_freeCount", {6,8}, 1,
               {{M::Count,3},{M::Clear,17},{M::TryInsert,153},{M::TryInsert,170},{M::TryInsert,173},
                {M::Remove,104},{M::Remove,107},{M::RemoveOut,108},{M::RemoveOut,111},{M::CopyEntries,57}});
        access(M::Version, dictionary, "_version", {6,8}, 1,
               {{M::TryInsert,223},{M::TryInsert,226},{M::EnsureCapacity,22},{M::EnsureCapacity,25},
                {M::TrimExcessCap,29},{M::TrimExcessCap,32}});
        access(M::Comparer, dictionary, "_comparer", {6,0x15,0x12,contract,1,0x13,0}, 1,
               {{M::CtorCapComparer,24},{M::CtorCapComparer,32},{M::CtorCapComparer,40},{M::CtorCapComparer,49},
                {M::GetComparer,7},{M::GetComparer,13},{M::ResizeFull,21},{M::ResizeFull,27},
                {M::TryInsert,16},{M::Remove,11},{M::RemoveOut,11}});

        access(M::EntryHash, entry, "hashCode", {6,9}, 6,
               {{M::ResizeFull,48},{M::ResizeFull,77},{M::TryInsert,52},{M::TryInsert,104},
                {M::TryInsert,204},{M::Remove,46},{M::RemoveOut,46},{M::CopyEntries,11}});
        access(M::EntryNext, entry, "next", {6,8}, 6,
               {{M::ResizeFull,36},{M::ResizeFull,70},{M::ResizeFull,87},
                {M::TryInsert,83},{M::TryInsert,135},{M::TryInsert,165},{M::TryInsert,210},
                {M::Remove,72},{M::Remove,81},{M::Remove,82},{M::Remove,88},{M::Remove,113},
                {M::RemoveOut,72},{M::RemoveOut,81},{M::RemoveOut,82},{M::RemoveOut,92},{M::RemoveOut,117},
                {M::CopyEntries,16},{M::CopyEntries,35},
                {M::ContainsValue,12},{M::ContainsValue,42},{M::ContainsValue,72}});
        access(M::EntryKey, entry, "key", {6,0x13,0}, 6,
               {{M::ResizeFull,46},{M::TryInsert,59},{M::TryInsert,111},{M::TryInsert,213},
                {M::Remove,57},{M::Remove,63},{M::Remove,92},
                {M::RemoveOut,57},{M::RemoveOut,63},{M::RemoveOut,96}});
        access(M::EntryValue, entry, "value", {6,0x13,1}, 6,
               {{M::TryInsert,70},{M::TryInsert,122},{M::TryInsert,215},
                {M::Remove,97},{M::RemoveOut,85},{M::RemoveOut,101},
                {M::ContainsValue,18},{M::ContainsValue,49},{M::ContainsValue,79}});
    }
};

}  // namespace pair_binding
}  // namespace

const typed::DictionaryMutation* ManagedCalls::dictionary_mutation() const {
    return index_ ? index_->dictionary_mutation.get() : nullptr;
}

const typed::DictionaryMutation* ManagedCalls::bind_dictionary_mutation(const typed::Module& source) {
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Private.CoreLib";
    })) return nullptr;
    const auto* lookup = bind_dictionary_lookup(source);
    if (!lookup) return nullptr;
    auto& index = *index_;
    if (index.dictionary_mutation) return index.dictionary_mutation.get();
    const auto dictionary = index.catalog.resolve(core_identity, "System.Collections.Generic.Dictionary`2");
    const auto& core = *index.modules.at(dictionary.module);
    if (core.module_init || core.identity != core_identity || !typed::linked_core_module(core.view()))
        throw ParseError{4, 0, "invalid dictionary mutation module"};
    const auto resolve = [&](std::string_view name) {
        const auto type = index.catalog.resolve(core_identity, name);
        if (type.module != dictionary.module) throw ParseError{4, 0, "wrong dictionary mutation type origin"};
        return 0x02000000u | type.type_rid;
    };
    const auto& t = core.tables;
    const auto value_type = resolve("System.ValueType");
    const auto object = resolve("System.Object");
    const auto nested = [&](uint32_t owner, std::string_view name, uint32_t flags, uint32_t base) {
        uint32_t rid = 0;
        for (uint32_t i = 1; i <= t.count(41); ++i) {
            if (t.get(41, i, 1) != (owner & 0xffffffu)) continue;
            const auto child = t.get(41, i, 0);
            if (t.string(t.get(2, child, 1)) != name) continue;
            if (rid || !t.string(t.get(2, child, 2)).empty() || t.get(2, child, 0) != flags ||
                t.get(2, child, 3) != ((base & 0xffffffu) << 2))
                throw ParseError{4, 0, "invalid dictionary mutation nested type"};
            rid = child;
        }
        if (!rid) throw ParseError{4, 0, "missing dictionary mutation nested type"};
        return 0x02000000u | rid;
    };
    const auto map = 0x02000000u | dictionary.type_rid;
    const auto pair = resolve("System.Collections.Generic.KeyValuePair`2");
    const auto entry = nested(map, "Entry", 0x10010b, value_type);
    const auto integer = resolve("System.Int32");
    const auto string_type = resolve("System.String");
    const auto runtime_type = resolve("System.RuntimeType");
    const auto intptr = resolve("System.IntPtr");
    if (core.view().classes.at(map).attributes != 0x102001u ||
        core.view().classes.at(string_type).attributes != 0x102101u)
        throw ParseError{4, 0, "invalid dictionary mutation types"};
    metadata::TypeNode arg;
    arg.kind = metadata::ElementType::I4;
    for (auto owner : {map, entry}) {
        if (core.signatures().type_arity(owner) != 2) throw ParseError{4, 0, "invalid dictionary mutation arity"};
        metadata::validate_generic_constraints(core.pe, core.tables, owner, {arg, arg});
    }
    auto graph = std::make_unique<typed::DictionaryMutation>();
    graph->module = &core.view();
    graph->integer = integer;
    graph->string_type = string_type;
    graph->runtime_type = runtime_type;
    graph->intptr_type = intptr;
    pair_binding::MutationBinder binder{
        {core, core.tables, map, pair}, *graph, entry,
        resolve("System.Collections.Generic.InsertionBehavior"),
        resolve("System.Collections.HashHelpers"),
        resolve("System.ReadOnlySpan`1"),
        resolve("System.Array"),
        resolve("System.Runtime.CompilerServices.RawData"),
        resolve("System.Runtime.CompilerServices.RawArrayData"),
        resolve("System.Runtime.CompilerServices.MethodTable"),
        resolve("System.Runtime.InteropServices.MemoryMarshal"),
        resolve("System.SpanHelpers"),
        resolve("System.Buffer"),
        resolve("System.Collections.Generic.EqualityComparer`1"),
        resolve("System.Collections.Generic.IEqualityComparer`1"),
        object,
        resolve("System.Runtime.CompilerServices.Unsafe"),
        resolve("System.ThrowHelper"),
        resolve("System.Type"),
        resolve("System.RuntimeTypeHandle"),
        runtime_type,
        intptr,
        resolve("System.Math"),
        string_type,
        resolve("System.Collections.Generic.NonRandomizedStringEqualityComparer"),
        resolve("System.Collections.Generic.IInternalStringEqualityComparer"),
        resolve("System.SR"),
        resolve("System.ArgumentException"),
        resolve("System.ArgumentOutOfRangeException"),
        resolve("System.ExceptionArgument"),
        resolve("System.Runtime.InteropServices.InAttribute"),
        resolve("System.Runtime.CompilerServices.RuntimeHelpers"),
        resolve("<PrivateImplementationDetails>")};
    binder.bind_shared(*lookup);
    binder.bind_services();
    binder.bind_errors();
    binder.bind_primes();
    binder.bind_array_ops();
    binder.bind_dictionary();
    index.dictionary_mutation = std::move(graph);
    return index.dictionary_mutation.get();
}
