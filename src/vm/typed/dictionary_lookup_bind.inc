// Included by managed_calls.cpp after the common Dictionary definitions.
namespace {
namespace pair_binding {

struct LookupBinder : Definitions {
    using L = typed::DictionaryLookup;
    L& graph;
    uint32_t entry, keys, comparer, equality, contract, equatable, object, unsafe, helper;
    uint32_t type, handle, runtime_type, helpers;

    Pattern keys_type() const { return {0x15,0x12,keys,2,0x13,0,0x13,1}; }
    Pattern entry_type() const { return {0x15,0x11,entry,2,0x13,0,0x13,1}; }

    const typed::Instruction& at(L::Target target, size_t index) const {
        return graph.bodies[target].fn.code.at(index);
    }

    void bind(L::Target target, const Method& m, uint32_t peak, std::initializer_list<uint32_t> ops,
              const Pattern& locals = {}) {
        auto& body = graph.bodies[target];
        auto& fn = body.fn;
        require(!fn.method && !m.has_sections && m.il_size && m.il_size <= 512 &&
                m.max_stack >= peak && m.max_stack <= 8, "invalid dictionary lookup bounds");
        if (!locals.empty()) {
            const auto rid = m.local_signature & mask;
            require(m.local_count == locals.at(1) && (m.local_signature >> 24) == 17 && rid &&
                    rid <= tables.count(17) && match(tables.blob(tables.get(17, rid, 0)), locals),
                    "invalid dictionary lookup locals");
        } else require(!m.local_signature && !m.local_count, "unexpected dictionary lookup locals");
        fn.owner = core.view().owners.at(m.token);
        fn.origin = &core.image;
        fn.method = &m;
        if (fn.owner == dictionary || fn.owner == keys)
            fn.declaring_arguments = {{typed::Kind::I32}, {typed::Kind::I32}};
        else if (fn.owner == equality) fn.declaring_arguments = {{typed::Kind::I32}};
        typed::decode(core.view(), fn);
        require(fn.code.size() == ops.size(), "unsupported dictionary lookup body length");
        size_t pos = 0;
        for (auto op : ops) {
            const auto& ins = fn.code[pos++];
            require(ins.op == op && !ins.is_volatile && !ins.alignment && !ins.tail && !ins.read_only &&
                    (!ins.constraint || (target == L::Hash && op == 0x6f)), "invalid dictionary lookup instruction");
            if (op == 0x72) {
                body.literal = metadata::UserStringHeap(core.pe).read(ins.operand, m.il_offset + ins.il + 1, 256);
                require(!body.literal.empty(), "empty dictionary error resource");
                graph.literal_units += body.literal.size();
            }
        }
        body.fields.assign(fn.code.size(), L::None);
        body.calls.assign(fn.code.size(), L::Size);
        graph.bytes += m.il_size;
    }

    void access(L::Field slot, uint32_t owner, std::string_view name, const Pattern& shape, uint32_t flags,
                std::initializer_list<std::pair<L::Target, size_t>> sites) {
        const auto pattern = owner == dictionary ? dictionary_type() : owner == keys ? keys_type() : entry_type();
        field(owner, name, shape, flags);
        for (const auto& site : sites) {
            const auto& ins = at(site.first, site.second);
            require(ins.op == 0x7b || ins.op == 0x7c, "invalid dictionary lookup field site");
            member(ins.operand, pattern, name, shape);
            graph.bodies[site.first].fields.at(site.second) = slot;
        }
    }

    void type_spec(uint32_t token, const Pattern& shape) const {
        require((token >> 24) == 27 && spec(token & mask, shape), "invalid dictionary lookup type argument");
    }

    void edge(L::Target from, size_t index, L::Target to, const Pattern& owner = {}, const Pattern& shape = {}) {
        const auto& ins = at(from, index);
        const auto* target = graph.bodies[to].fn.method;
        require(target && (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73), "unbound dictionary lookup call");
        if (!owner.empty()) member(ins.operand, owner, target->name, shape);
        else require(ins.operand == target->token, "invalid dictionary lookup definition");
        graph.bodies[from].calls.at(index) = to;
    }

    void generic(L::Target from, size_t index, L::Target to, const Pattern& signature) {
        const auto& ins = at(from, index);
        const auto rid = ins.operand & mask;
        const auto& method = *graph.bodies[to].fn.method;
        require(ins.op == 0x28 && ins.operand >> 24 == 43 && rid && rid <= tables.count(43) &&
                tables.get(43, rid, 0) == ((method.token & mask) << 1) &&
                match(tables.blob(tables.get(43, rid, 1)), signature), "invalid dictionary lookup instantiation");
        graph.bodies[from].calls.at(index) = to;
    }

    void pointers() {
        const auto& empty = method(unsafe, "NullRef", {0x10,1,0,0x10,0x1e,0}, 0x96, 0x100);
        const auto& test = method(unsafe, "IsNullRef", {0x10,1,1,2,0x10,0x1e,0}, 0x96, 0x100);
        bind(L::NullEntry, empty, 1, {0x16,0xe0,0x28,0x2a});
        bind(L::NullValue, empty, 1, {0x16,0xe0,0x28,0x2a});
        bind(L::IsNull, test, 2, {2,0x28,0x16,0xe0,0xfe01,0x2a});
        graph.bodies[L::AsRef].fn.method = &method(unsafe, "AsRef", {0x10,1,1,0x10,0x1e,0,0x0f,1}, 0x96, 0x100);
        graph.bodies[L::AsPointer].fn.method = &method(unsafe, "AsPointer",
                                                       {0x10,1,1,0x0f,1,0x10,0x1e,0}, 0x96, 0x100);
        generic(L::NullEntry, 2, L::AsRef, {0x0a,1,0x1e,0});
        generic(L::NullValue, 2, L::AsRef, {0x0a,1,0x1e,0});
        generic(L::IsNull, 1, L::AsPointer, {0x0a,1,0x1e,0});
    }

    void runtime(uint32_t native, uint32_t table, uint32_t gc) {
        bind(L::FromHandle, method(type, "GetTypeFromHandle", {0,1,0x12,type,0x11,handle}, 0x96),
             1, {0x0f,0x7b,0x2a});
        const auto slot = field(handle, "m_type", {6,0x12,runtime_type}, 3);
        require(at(L::FromHandle,0).operand == 0 && at(L::FromHandle,1).operand == (0x04000000u | slot),
                "wrong dictionary key type handle");
        graph.bodies[L::FromHandle].fields[1] = L::RuntimeClass;
        bind(L::ValueType, method(type, "get_IsValueType", {0x20,0,2}, 0x886), 1, {2,0x6f,0x2a});
        const auto& declaration = method(type, "IsValueTypeImpl", {0x20,0,2}, 0x1c4);
        require(at(L::ValueType,1).operand == declaration.token, "wrong dictionary value-type query");
        bind(L::ValueTypeImpl, method(runtime_type, "IsValueTypeImpl", {0x20,0,2}, 0xc4), 2,
             {2,0x28,10,0x12,0x28,0x2c,2,0xd0,0x28,0x6f,0x2a,0x12,0x28,0x28,2,0x28,0x2a},
             {7,1,0x11,native});
        graph.bodies[L::ValueType].calls[1] = L::ValueTypeImpl;
        bind(L::GetNative, method(runtime_type, "GetNativeTypeHandle", {0x20,0,0x11,native}, 0x83), 1,
             {2,0x7b,0x73,0x2a});
        bind(L::NativeCtor, method(native, ".ctor", {0x20,1,1,0x0f,1}, 0x1886, 0x100), 2, {2,3,0x7d,0x2a});
        bind(L::Descriptor, method(native, "get_IsTypeDesc", {0x20,0,2}, 0x886, 0x100), 2,
             {2,0x7b,0x18,0xd3,0x5f,0x16,0xd3,0xfe03,0x2a});
        bind(L::AsTable, method(native, "AsMethodTable", {0x20,0,0x0f,0x11,table}, 0x86, 0x100), 1,
             {2,0x7b,0x2a});
        bind(L::TableValueType, method(table, "get_IsValueType", {0x20,0,2}, 0x886), 2,
             {2,0x7b,0x20,0x5f,0x20,0xfe01,0x2a});
        bind(L::KeepAlive, method(gc, "KeepAlive", {0,1,1,0x1c}, 0x96, 8), 0, {0x2a});
        const auto native_field = 0x04000000u | field(runtime_type, "m_handle", {6,0x18}, 3);
        const auto address = 0x04000000u | field(native, "m_asTAddr", {6,0x0f,1}, 0x21);
        const auto flags = 0x04000000u | field(table, "Flags", {6,9}, 1);
        require(at(L::GetNative,1).operand == native_field && at(L::NativeCtor,2).operand == address &&
                at(L::Descriptor,1).operand == address && at(L::AsTable,1).operand == address &&
                at(L::TableValueType,1).operand == flags && at(L::TableValueType,2).operand == 0xc0000 &&
                at(L::TableValueType,4).operand == L::value_category, "invalid dictionary type handle fields");
        graph.bodies[L::GetNative].fields[1] = L::Native;
        graph.bodies[L::NativeCtor].fields[2] = L::Address;
        graph.bodies[L::Descriptor].fields[1] = L::Address;
        graph.bodies[L::AsTable].fields[1] = L::Address;
        graph.bodies[L::TableValueType].fields[1] = L::Flags;
        edge(L::GetNative, 2, L::NativeCtor);
        edge(L::ValueTypeImpl, 1, L::GetNative);
        edge(L::ValueTypeImpl, 4, L::Descriptor);
        edge(L::ValueTypeImpl, 8, L::FromHandle);
        edge(L::ValueTypeImpl, 12, L::AsTable);
        edge(L::ValueTypeImpl, 13, L::TableValueType);
        edge(L::ValueTypeImpl, 15, L::KeepAlive);
        const auto& subclass = method(type, "IsSubclassOf", {0x20,1,2,0x12,type}, 0x1c6);
        require(at(L::ValueTypeImpl,3).operand == 0 && at(L::ValueTypeImpl,5).target == 11 &&
                at(L::ValueTypeImpl,7).operand == graph.value_type &&
                at(L::ValueTypeImpl,9).operand == subclass.token && at(L::ValueTypeImpl,11).operand == 0,
                "invalid dictionary type query control flow");
    }

    void comparison() {
        // Reuse the existing closed Int32 override graph. The dictionary key
        // is !0 at the new call sites, whereas pair value comparisons use !1.
        graph.equality.image = &core.image;
        Binder binder{{core, tables, dictionary, pair}, graph.equality, 0};
        binder.comparer = comparer;
        binder.equality = equality;
        binder.equatable = equatable;
        binder.integer = graph.integer;
        binder.comparison(false);
        graph.bytes += graph.equality.bytes;
        graph.bodies[L::DefaultComparer].fn.method = graph.equality.methods[Graph::DefaultComparer].fn.method;
        graph.bodies[L::Equal].fn.method = graph.equality.methods[Graph::Equals].fn.method;
        const Pattern hash{0x20,1,8,0x13,0};
        method(comparer, "GetHashCode", hash, 0x05c6);
        bind(L::Hash, method(equality, "GetHashCode", hash, 0xc6, 0x100),
             1, {3,0x8c,0x2d,0x16,0x2a,0x0f,0x6f,0x2a});
        bind(L::IntHash, method(graph.integer, "GetHashCode", {0x20,0,8}, 0xc6), 1, {2,0x4a,0x2a});
        type_spec(at(L::Hash,1).operand, {0x13,0});
        type_spec(at(L::Hash,6).constraint, {0x13,0});
        const auto& decl = method(object, "GetHashCode", {0x20,0,8}, 0x1c6);
        require(at(L::Hash,2).target == 5 && at(L::Hash,5).operand == 1 && at(L::Hash,6).operand == decl.token,
                "invalid dictionary constrained hash call");
        graph.bodies[L::Hash].calls[6] = L::IntHash;
    }

    void buckets() {
        bind(L::FastMod, method(helpers, "FastMod", {0,3,9,9,9,0x0b}, 0x96, 0x100), 3,
             {4,2,0x6e,0x5a,0x1f,0x64,0x17,0x6a,0x58,3,0x6e,0x5a,0x1f,0x64,0x6d,0x2a});
        require(at(L::FastMod,4).operand == 32 && at(L::FastMod,12).operand == 32,
                "invalid dictionary index shifts");
        bind(L::Bucket, method(dictionary, "GetBucket", {0x20,1,0x10,8,9}, 0x81, 0x100), 4,
             {2,0x7b,0x0a,6,3,6,0x8e,0x69,2,0x7b,0x28,0x8f,0x2a}, {7,1,0x1d,8});
        require(at(L::Bucket,11).operand == graph.integer, "wrong dictionary bucket element");
        edge(L::Bucket, 10, L::FastMod);
        access(L::Multiplier, dictionary, "_fastModMultiplier", {6,0x0b}, 1, {{L::Bucket,9}});
    }

    void errors(uint32_t missing, uint32_t invalid, uint32_t resources) {
        bind(L::Missing, method(helper, "ThrowKeyNotFoundException", {0x10,1,1,1,0x1e,0}, 0x93),
             1, {2,0x8c,0x28,0x7a});
        type_spec(at(L::Missing,1).operand, {0x1e,0});
        bind(L::MissingError, method(helper, "GetKeyNotFoundException", {0,1,0x12,missing,0x1c}, 0x91),
             2, {0x28,2,0x28,0x73,0x2a});
        bind(L::MissingText, method(resources, "get_Arg_KeyNotFoundWithKey", {0,0,0x0e}, 0x893),
             1, {0x72,0x28,0x2a});
        bind(L::Concurrent, method(helper, "ThrowInvalidOperationException_ConcurrentOperationsNotSupported",
                                   {0,0,1}, 0x93), 1, {0x28,0x73,0x7a});
        bind(L::ConcurrentText, method(resources, "get_InvalidOperation_ConcurrentOperationsNotSupported",
                                       {0,0,0x0e}, 0x893), 1, {0x72,0x28,0x2a});
        graph.bodies[L::Resource].fn.method = &method(resources, "GetResourceString", {0,1,0x0e,0x0e}, 0x93);
        graph.bodies[L::Format].fn.method = &method(resources, "Format", {0,2,0x0e,0x0e,0x1c}, 0x93);
        graph.bodies[L::NewKey].fn.method = &method(missing, ".ctor", {0x20,1,1,0x0e}, 0x1886);
        graph.bodies[L::NewInvalid].fn.method = &method(invalid, ".ctor", {0x20,1,1,0x0e}, 0x1886);
        edge(L::Missing, 2, L::MissingError);
        edge(L::MissingError, 0, L::MissingText);
        edge(L::MissingError, 2, L::Format);
        edge(L::MissingError, 3, L::NewKey);
        edge(L::MissingText, 1, L::Resource);
        edge(L::Concurrent, 0, L::ConcurrentText);
        edge(L::Concurrent, 1, L::NewInvalid);
        edge(L::ConcurrentText, 1, L::Resource);
    }

    void find(uint32_t argument) {
        const Pattern locals{7,11,0x10,0x15,0x11,entry,2,0x13,0,0x13,1,0x10,0x13,1,
                             0x15,0x12,contract,1,0x13,0,9,8,0x1d,0x15,0x11,entry,2,0x13,0,0x13,1,
                             9,9,8,0x1d,0x15,0x11,entry,2,0x13,0,0x13,1,9};
        bind(L::Find, method(dictionary, "FindValue", {0x20,1,0x10,0x13,1,0x13,0}, 0x83), 3, {
              3,0x8c,0x2d,0x1a,0x28,0x28,10,2,0x7b,0x39,2,0x7b,12,0xd0,0x28,0x28,0x2c,8,0x2d,0x28,
              3,0x6f,13,2,9,0x28,0x4a,0x13,2,0x7b,0x13,0x16,0x13,0x11,0x17,0x59,0x13,0x11,0x11,0x8e,
              0x69,0x41,0x11,0x11,0x8f,10,6,0x7b,9,0x33,0x28,6,0x7b,3,0x6f,0x3a,6,0x7b,0x13,0x11,
              0x17,0x58,0x13,0x11,0x11,0x8e,0x69,0x36,0x2b,8,3,0x6f,0x13,2,0x11,0x28,0x4a,0x13,2,0x7b,
              0x13,0x16,0x13,0x11,0x17,0x59,0x13,0x11,0x11,0x8e,0x69,0x34,0x11,0x11,0x8f,10,6,0x7b,0x11,0x33,
              8,6,0x7b,3,0x6f,0x2d,6,0x7b,0x13,0x11,0x17,0x58,0x13,0x11,0x11,0x8e,0x69,0x36,0x28,6,
              0x7c,11,7,0x2a,0x28,11,0x2b}, locals);
        const uint32_t slots[]{4,5,6,4,4,4,5,5,4,4,6,6,6,5,7,7,8,9,10,8,8,8,9,9,8,7,8,10,10,10,9};
        const uint32_t jumps[]{5,124,69,69,124,56,119,37,118,124,106,119,87,122};
        size_t local = 0, jump = 0;
        for (const auto& ins : graph.bodies[L::Find].fn.code) {
            if (ins.op == 0x11 || ins.op == 0x13)
                require(local < std::size(slots) && ins.operand == slots[local++], "invalid dictionary local");
            if (ins.op >= 0x2b && ins.op <= 0x44)
                require(jump < std::size(jumps) && ins.target == jumps[jump++], "invalid dictionary branch");
        }
        require(local == std::size(slots) && jump == std::size(jumps), "incomplete dictionary lookup control flow");
        type_spec(at(L::Find,1).operand, {0x13,0});
        type_spec(at(L::Find,13).operand, {0x13,0});
        type_spec(at(L::Find,44).operand, entry_type());
        type_spec(at(L::Find,94).operand, entry_type());
        access(L::Buckets, dictionary, "_buckets", {6,0x1d,8}, 1, {{L::Find,8},{L::Bucket,1}});
        access(L::Comparer, dictionary, "_comparer", {6,0x15,0x12,contract,1,0x13,0}, 1, {{L::Find,11}});
        access(L::Entries, dictionary, "_entries", {6,0x1d,0x15,0x11,entry,2,0x13,0,0x13,1}, 1,
               {{L::Find,29},{L::Find,79}});
        access(L::EntryHash, entry, "hashCode", {6,9}, 6, {{L::Find,47},{L::Find,97}});
        access(L::EntryKey, entry, "key", {6,0x13,0}, 6, {{L::Find,52},{L::Find,102}});
        access(L::EntryNext, entry, "next", {6,8}, 6, {{L::Find,57},{L::Find,107}});
        access(L::EntryValue, entry, "value", {6,0x13,1}, 6, {{L::Find,120}});
        generic(L::Find, 5, L::NullEntry, {0x0a,1,0x15,0x11,entry,2,0x13,0,0x13,1});
        generic(L::Find, 124, L::NullValue, {0x0a,1,0x13,1});
        edge(L::Find, 14, L::FromHandle);
        edge(L::Find, 15, L::ValueType);
        const Pattern owner{0x15,0x12,comparer,1,0x13,0};
        const Pattern getter{0,0,0x15,0x12,comparer,1,0x13,0};
        const Pattern hash{0x20,1,8,0x13,0};
        const Pattern equal{0x20,2,2,0x13,0,0x13,0};
        edge(L::Find, 19, L::DefaultComparer, owner, getter);
        edge(L::Find, 50, L::DefaultComparer, owner, getter);
        edge(L::Find, 21, L::Hash, owner, hash);
        edge(L::Find, 54, L::Equal, owner, equal);
        for (auto i : {25,75}) edge(L::Find, i, L::Bucket, dictionary_type(), {0x20,1,0x10,8,9});
        edge(L::Find, 118, L::Concurrent);
        // Both guards are retained in the decoded body. The verified Int32
        // box and null custom comparer exclude these three sites. Reject any
        // attempt to enter them with a different closed substitution.
        const auto& empty = method(helper, "ThrowArgumentNullException", {0,1,1,0x11,argument}, 0x93);
        require(at(L::Find,4).operand == empty.token, "wrong dictionary null-key target");
        method(contract, "GetHashCode", hash, 0x05c6);
        method(contract, "Equals", equal, 0x05c6);
        const Pattern face{0x15,0x12,contract,1,0x13,0};
        member(at(L::Find,71).operand, face, "GetHashCode", hash);
        member(at(L::Find,104).operand, face, "Equals", equal);
    }

    void readonly_queries(uint32_t wrapper, uint32_t map_interface) {
        const Pattern receiver{0x15,0x12,wrapper,2,0x13,0,0x13,1};
        const Pattern contract_type{0x15,0x12,map_interface,2,0x13,0,0x13,1};
        const Pattern backing{6,0x15,0x12,map_interface,2,0x13,0,0x13,1};
        interface_spec(wrapper, contract_type);
        interface_spec(dictionary, contract_type);
        field(wrapper, "m_dictionary", backing, 0x21);
        const auto query = [&](L::Target from, L::Target to, const Pattern& shape, bool getter) {
            const auto name = graph.bodies[to].fn.method->name;
            method(map_interface, name, shape, getter ? 0x0dc6u : 0x05c6u);
            const auto& body = method(wrapper, name, shape, getter ? 0x09e6u : 0x01e6u);
            // Check the fixed-width forwarding shape before decoding any operands.
            // Otherwise a missing ldfld/callvirt turns the following metadata token
            // into unrelated local-variable opcodes in the general decoder.
            const bool byref = from == L::ReadOnlyTryGet;
            const size_t call_offset = byref ? 8u : 7u;
            const auto& bytes = core.image.bytes;
            require(body.il_offset <= bytes.size() && body.il_size <= bytes.size() - body.il_offset &&
                    body.il_size == call_offset + 6u, "invalid read-only dictionary forwarding length");
            const auto* il = bytes.data() + body.il_offset;
            require(il[0] == 0x02 && il[1] == 0x7b && il[6] == 0x03 && (!byref || il[7] == 0x04) &&
                    il[call_offset] == 0x6f && il[call_offset + 5u] == 0x2a,
                    "invalid read-only dictionary forwarder");
            if (byref)
                bind(from, body, 3, {2,0x7b,3,4,0x6f,0x2a});
            else
                bind(from, body, 2, {2,0x7b,3,0x6f,0x2a});
            auto& linked = graph.bodies[from];
            linked.fn.declaring_arguments = {{typed::Kind::I32}, {typed::Kind::I32}};
            member(at(from, 1).operand, receiver, "m_dictionary", backing);
            linked.fields.at(1) = L::Dictionary;
            edge(from, from == L::ReadOnlyTryGet ? 4 : 3, to, contract_type, shape);
        };
        query(L::ReadOnlyContains, L::Contains, {0x20,1,2,0x13,0}, false);
        query(L::ReadOnlyItem, L::Item, {0x20,1,0x13,1,0x13,0}, true);
        query(L::ReadOnlyTryGet, L::TryGet, {0x20,2,2,0x13,0,0x10,0x13,1}, false);
    }

    void queries() {
        bind(L::TryGet, method(dictionary, "TryGetValue", {0x20,2,2,0x13,0,0x10,0x13,1}, 0x01e6), 2,
             {2,3,0x28,0x0a,6,0x28,0x2d,4,6,0x71,0x81,0x17,0x2a,4,0xfe15,0x16,0x2a},
             {7,1,0x10,0x13,1});
        bind(L::Item, method(dictionary, "get_Item", {0x20,1,0x13,1,0x13,0}, 0x09e6), 2,
             {2,3,0x28,0x0a,6,0x28,0x2d,6,0x71,0x2a,3,0x28,0x12,0xfe15,7,0x2a},
             {7,2,0x10,0x13,1,0x13,1});
        const Pattern contains{0x20,1,2,0x13,0};
        bind(L::Contains, method(dictionary, "ContainsKey", contains, 0x01e6), 2, {2,3,0x28,0x28,0x16,0xfe01,0x2a});
        bind(L::KeyContains, method(keys, "Contains", contains, 0x01e6), 2, {2,0x7b,3,0x6f,0x2a});
        access(L::Dictionary, keys, "_dictionary", {6,0x15,0x12,dictionary,2,0x13,0,0x13,1}, 0x21,
               {{L::KeyContains,1}});
        edge(L::KeyContains, 3, L::Contains, dictionary_type(), contains);
        for (auto target : {L::TryGet,L::Item,L::Contains}) {
            edge(target, 2, L::Find, dictionary_type(), {0x20,1,0x10,0x13,1,0x13,0});
            generic(target, target == L::Contains ? 3 : 5, L::IsNull, {0x0a,1,0x13,1});
        }
        require(at(L::TryGet,6).target == 13 && at(L::Item,6).target == 10 && at(L::Item,12).operand == 1,
                "invalid dictionary query target");
        for (auto i : {9,10,14}) type_spec(at(L::TryGet,i).operand, {0x13,1});
        for (auto i : {8,13}) type_spec(at(L::Item,i).operand, {0x13,1});
        generic(L::Item, 11, L::Missing, {0x0a,1,0x13,0});
    }
};

}  // namespace pair_binding
}  // namespace

const typed::DictionaryLookup* ManagedCalls::dictionary_lookup() const {
    return index_ ? index_->dictionary_lookup.get() : nullptr;
}

const typed::DictionaryLookup* ManagedCalls::bind_dictionary_lookup(const typed::Module& source) {
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Private.CoreLib";
    })) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.by_image.count(&source.image)) throw ParseError{4, 0, "unregistered dictionary lookup source"};
    if (index.dictionary_lookup) return index.dictionary_lookup.get();
    const auto dictionary = index.catalog.resolve(core_identity, "System.Collections.Generic.Dictionary`2");
    const auto& core = *index.modules.at(dictionary.module);
    if (core.module_init || core.identity != core_identity || !typed::linked_core_module(core.view()))
        throw ParseError{4, 0, "invalid dictionary lookup module"};
    const auto resolve = [&](std::string_view name) {
        const auto type = index.catalog.resolve(core_identity, name);
        if (type.module != dictionary.module) throw ParseError{4, 0, "wrong dictionary lookup type origin"};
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
                throw ParseError{4, 0, "invalid dictionary nested type"};
            rid = child;
        }
        if (!rid) throw ParseError{4, 0, "missing dictionary nested type"};
        return 0x02000000u | rid;
    };
    const auto map = 0x02000000u | dictionary.type_rid;
    const auto pair = resolve("System.Collections.Generic.KeyValuePair`2");
    const auto keys = nested(map, "KeyCollection", 0x100102, object);
    const auto entry = nested(map, "Entry", 0x10010b, value_type);
    const auto integer = resolve("System.Int32");
    const auto type = resolve("System.Type");
    const auto info = resolve("System.Reflection.TypeInfo");
    const auto runtime_type = resolve("System.RuntimeType");
    const auto extends = [&](uint32_t child, uint32_t parent) {
        return t.get(2, child & 0xffffffu, 3) == ((parent & 0xffffffu) << 2);
    };
    if (core.view().classes.at(map).attributes != 0x102001u || !extends(integer, value_type) ||
        !extends(runtime_type, info) || !extends(info, type))
        throw ParseError{4, 0, "invalid dictionary lookup type hierarchy"};
    metadata::TypeNode argument;
    argument.kind = metadata::ElementType::I4;
    for (auto owner : {map, entry, keys}) {
        if (core.signatures().type_arity(owner) != 2) throw ParseError{4, 0, "invalid dictionary lookup arity"};
        metadata::validate_generic_constraints(core.pe, core.tables, owner, {argument, argument});
    }
    auto graph = std::make_unique<typed::DictionaryLookup>();
    graph->module = &core.view();
    graph->integer = integer;
    graph->value_type = value_type;
    pair_binding::LookupBinder binder{{core, core.tables, map, pair}, *graph, entry, keys,
        resolve("System.Collections.Generic.EqualityComparer`1"),
        resolve("System.Collections.Generic.GenericEqualityComparer`1"),
        resolve("System.Collections.Generic.IEqualityComparer`1"), resolve("System.IEquatable`1"), object,
        resolve("System.Runtime.CompilerServices.Unsafe"), resolve("System.ThrowHelper"), type,
        resolve("System.RuntimeTypeHandle"), runtime_type, resolve("System.Collections.HashHelpers")};
    binder.pointers();
    const auto native = resolve("System.Runtime.CompilerServices.TypeHandle");
    const auto table = resolve("System.Runtime.CompilerServices.MethodTable");
    if (!extends(native, value_type) || !extends(table, value_type) ||
        core.view().classes.at(native).attributes != 0x100108u ||
        core.view().classes.at(table).attributes != 0x100110u)
        throw ParseError{4, 0, "invalid dictionary runtime type projection"};
    binder.runtime(native, table, resolve("System.GC"));
    binder.comparison();
    binder.buckets();
    binder.errors(resolve("System.Collections.Generic.KeyNotFoundException"),
                  resolve("System.InvalidOperationException"), resolve("System.SR"));
    binder.find(resolve("System.ExceptionArgument"));
    binder.queries();
    const auto wrapper = resolve("System.Collections.ObjectModel.ReadOnlyDictionary`2");
    const auto map_interface = resolve("System.Collections.Generic.IDictionary`2");
    if (!extends(wrapper, object) || core.view().classes.at(wrapper).attributes != 0x102001u)
        throw ParseError{4, 0, "invalid read-only dictionary hierarchy"};
    for (auto owner : {wrapper, map_interface}) {
        if (core.signatures().type_arity(owner) != 2)
            throw ParseError{4, 0, "invalid read-only dictionary arity"};
        metadata::validate_generic_constraints(core.pe, core.tables, owner, {argument, argument});
    }
    binder.readonly_queries(wrapper, map_interface);
    index.dictionary_lookup = std::move(graph);
    return index.dictionary_lookup.get();
}
