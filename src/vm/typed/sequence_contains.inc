// Included in linked_sequence.cpp. Closed Int32 Enumerable.Contains<T>
// binding and CoreLib helper bodies (SZArrayHelper.Contains, List<T>.Contains,
// RangeIterator/RepeatIterator/IListSkipTakeIterator/Where/Select overrides,
// Type.get_IsValueType, EqualityComparer<Int32>.Default, MemoryExtensions.IndexOf).

struct LinkedSequence::Graph::ContainsPlan {
    std::deque<Body> linq_bodies;
    std::deque<Body> core_bodies;
    std::unique_ptr<LinkedListItem> array_index_of;
    std::unique_ptr<LinkedListItem> list_contains;
    std::unique_ptr<LinkedTimeDefault> default_comparer;
    std::unique_ptr<LinkedTimeDefault> comparer_equals;
    std::unique_ptr<LinkedScalarConversion> truncate_u32;
    std::unique_ptr<LinkedTrySpan> skip_take_span;
    const Method* icoll_contains = nullptr;
    const Method* iter_contains = nullptr;
    const Body* sz_contains = nullptr;
    const Body* range_contains = nullptr;
    const Body* repeat_contains = nullptr;
    const Body* skip_take_list_contains = nullptr;
    const Body* iter_contains_base = nullptr;
    const Body* span_contains = nullptr;
    const Body* math_min = nullptr;
    const Body* span_slice = nullptr;
    const Body* span_slice_ctor = nullptr;
    const Body* memory_index_of = nullptr;
    const Body* value_type_root = nullptr;
    const Body* list_enum_get = nullptr;
    uint32_t list_type_rid = 0;
    uint32_t list_enum_owner = 0;
    uint32_t comparer_owner = 0;
    bool has_collections = false;
    bool has_interop = false;
    std::map<uint32_t, Edge> overrides;
};

namespace {

uint32_t find_core_type(const Module& core, std::string_view ns, std::string_view name) {
    const auto& t = core.tables;
    uint32_t found = 0;
    for (uint32_t rid = 1; rid <= t.count(2); ++rid) {
        if (t.string(t.get(2, rid, 1)) != name || t.string(t.get(2, rid, 2)) != ns) continue;
        if (found) throw ParseError{5, 0, "ambiguous core type"};
        found = 0x02000000u | rid;
    }
    if (!found) throw ParseError{5, 0, "missing core type"};
    return found;
}

const Method& find_core_method(const Module& core, uint32_t owner, std::string_view name,
                               std::initializer_list<uint8_t> sig, uint32_t flags, uint32_t impl = 0) {
    const auto& t = core.tables;
    const auto rid = owner & 0xffffffu;
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    const Method* found = nullptr;
    for (auto row = t.get(2, rid, 5); row < end; ++row) {
        const auto& m = core.image.methods.at(row - 1);
        if (m.name != name) continue;
        const auto blob = t.blob(t.get(6, row, 4));
        if (blob.size != sig.size() ||
            std::memcmp(core.image.bytes.data() + blob.offset, sig.begin(), sig.size()) != 0) continue;
        if (found || m.flags != flags || m.impl_flags != impl || core.owners.at(m.token) != owner)
            throw ParseError{5, m.signature_offset, "invalid core helper method"};
        found = &m;
    }
    if (!found) throw ParseError{5, 0, "missing core helper method"};
    return *found;
}

uint32_t find_core_field(const Module& core, uint32_t owner, std::string_view name, uint32_t flags) {
    const auto& t = core.tables;
    const auto rid = owner & 0xffffffu;
    const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    uint32_t found = 0;
    for (auto row = t.get(2, rid, 4); row < end; ++row) {
        if (t.string(t.get(4, row, 1)) != name) continue;
        if (found || t.get(4, row, 0) != flags) throw ParseError{5, 0, "invalid core helper field"};
        found = 0x04000000u | row;
    }
    if (!found) throw ParseError{5, 0, "missing core helper field"};
    return found;
}

}  // namespace

void LinkedSequence::Graph::ensure_comparer_plans() {
    auto& plan = *contains_plan;
    if (plan.default_comparer && plan.comparer_equals) return;
    const auto comparer = find_core_type(core, "System.Collections.Generic", "EqualityComparer`1");
    plan.comparer_owner = comparer;
    TimeComparerRequest get_req;
    get_req.receiver = TimeComparerRequest::integer_equality(8);
    get_req.name = "get_Default";
    const auto get_target = time_comparer_target(core, get_req, comparer, 0);
    TypeNode i4;
    i4.kind = E::I4;
    for (auto tok : {comparer, get_target.implementation, get_target.constraint})
        metadata::validate_generic_constraints(core.pe, core.tables, tok, {i4});
    plan.default_comparer = std::make_unique<LinkedTimeDefault>(core, get_req, get_target);
    cost += plan.default_comparer->bytes();

    TimeComparerRequest eq_req;
    eq_req.receiver = TimeComparerRequest::integer_equality(8);
    eq_req.name = "Equals";
    const auto eq_target = time_comparer_target(core, eq_req, comparer, 0);
    plan.comparer_equals = std::make_unique<LinkedTimeDefault>(core, eq_req, eq_target);
    cost += plan.comparer_equals->bytes();
}

const Body& LinkedSequence::Graph::build_math_min() {
    auto& plan = *contains_plan;
    if (plan.math_min) return *plan.math_min;
    const auto math_type = find_core_type(core, "System", "Math");
    const auto& method = find_core_method(core, math_type, "Min", {0, 2, 8, 8, 8}, 0x96);
    if (!method.rva || !method.il_size || method.il_size > 32 || method.local_count || method.has_sections)
        throw ParseError{5, method.signature_offset, "invalid Math.Min body"};
    if (plan.core_bodies.size() >= 32) throw ParseError{7, method.il_offset, "contains core body limit"};
    auto& body = plan.core_bodies.emplace_back();
    body.fn.origin = &core.image;
    body.fn.owner = math_type;
    body.fn.method = &method;
    decode(core, body.fn);
    body.edges.resize(body.fn.code.size());
    for (const auto& ins : body.fn.code) {
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            throw ParseError{5, method.il_offset + ins.il, "invalid Math.Min prefix"};
        switch (ins.op) {
        case 0x02: case 0x03: case 0x2a: case 0x2f: case 0x30: case 0x31: case 0x32: break;
        default: throw ParseError{5, method.il_offset + ins.il, "invalid Math.Min instruction"};
        }
    }
    cost += method.il_size;
    body.complete = true;
    plan.math_min = &body;
    return body;
}

// Bind the exact 8-method CoreLib chain for Type::get_IsValueType on Int32:
// Type.get_IsValueType -> RuntimeType.IsValueTypeImpl -> GetNativeTypeHandle
// -> TypeHandle..ctor / get_IsTypeDesc / AsMethodTable -> MethodTable.get_IsValueType
// -> GC.KeepAlive.
const Body& LinkedSequence::Graph::build_contains_value_type() {
    auto& plan = *contains_plan;
    if (plan.value_type_root) return *plan.value_type_root;
    const auto type_tok = find_core_type(core, "System", "Type");
    const auto rtype_tok = find_core_type(core, "System", "RuntimeType");
    const auto native_tok = find_core_type(core, "System.Runtime.CompilerServices", "TypeHandle");
    const auto table_tok = find_core_type(core, "System.Runtime.CompilerServices", "MethodTable");
    const auto gc_tok = find_core_type(core, "System", "GC");
    const auto vtype_tok = find_core_type(core, "System", "ValueType");
    const auto add_core = [&](const Method& method) -> Body& {
        if (plan.core_bodies.size() >= 32) throw ParseError{7, method.il_offset, "value-type body limit"};
        if (!method.rva || !method.il_size || method.il_size > 128 || method.has_sections)
            throw ParseError{5, method.signature_offset, "invalid value-type body"};
        auto& body = plan.core_bodies.emplace_back();
        body.fn.origin = &core.image;
        body.fn.owner = core.owners.at(method.token);
        body.fn.method = &method;
        decode(core, body.fn);
        body.edges.resize(body.fn.code.size());
        cost += method.il_size;
        return body;
    };
    const auto& get_vt = find_core_method(core, type_tok, "get_IsValueType", {0x20, 0, 2}, 0x886);
    const auto& vt_decl = find_core_method(core, type_tok, "IsValueTypeImpl", {0x20, 0, 2}, 0x1c4);
    const auto& vt_impl = find_core_method(core, rtype_tok, "IsValueTypeImpl", {0x20, 0, 2}, 0xc4);
    const auto& is_desc = find_core_method(core, native_tok, "get_IsTypeDesc", {0x20, 0, 2}, 0x886, 0x100);
    const auto& tbl_vt = find_core_method(core, table_tok, "get_IsValueType", {0x20, 0, 2}, 0x886);
    const auto& keep_alive = find_core_method(core, gc_tok, "KeepAlive", {0, 1, 1, 0x1c}, 0x96, 8);
    const auto& get_native = projection_method(core, rtype_tok, "GetNativeTypeHandle");
    const auto& native_ctor = projection_method(core, native_tok, ".ctor");
    const auto& as_table = projection_method(core, native_tok, "AsMethodTable");
    const auto f_handle = find_core_field(core, rtype_tok, "m_handle", 3);
    const auto f_addr = find_core_field(core, native_tok, "m_asTAddr", 0x21);
    const auto f_flags = find_core_field(core, table_tok, "Flags", 1);

    auto& b_get = add_core(get_vt);
    auto& b_impl = add_core(vt_impl);
    auto& b_native = add_core(get_native);
    auto& b_ctor = add_core(native_ctor);
    auto& b_desc = add_core(is_desc);
    auto& b_as = add_core(as_table);
    auto& b_tbl = add_core(tbl_vt);
    auto& b_gc = add_core(keep_alive);

    // Validate exact call/field structure in each CoreLib method.
    if (b_get.fn.code.size() != 3 || b_get.fn.code[0].op != 0x02 || b_get.fn.code[1].op != 0x6f ||
        b_get.fn.code[1].operand != vt_decl.token || b_get.fn.code[2].op != 0x2a)
        throw ParseError{5, get_vt.il_offset, "invalid Type.get_IsValueType IL"};
    b_get.edges[1] = {Op::ValueTypeQuery, &vt_impl, &b_impl};
    b_get.complete = true;

    if (b_native.fn.code.size() != 4 || b_native.fn.code[0].op != 0x02 || b_native.fn.code[1].op != 0x7b ||
        b_native.fn.code[1].operand != f_handle || b_native.fn.code[2].op != 0x73 ||
        b_native.fn.code[2].operand != native_ctor.token || b_native.fn.code[3].op != 0x2a)
        throw ParseError{5, get_native.il_offset, "invalid GetNativeTypeHandle IL"};
    b_native.edges[1].op = Op::ValueTypeField;
    b_native.edges[1].tag = 1;  // RuntimeType.m_handle
    b_native.edges[2] = {Op::ValueTypeQuery, &native_ctor, &b_ctor};
    b_native.complete = true;

    if (b_ctor.fn.code.size() != 4 || b_ctor.fn.code[0].op != 0x02 || b_ctor.fn.code[1].op != 0x03 ||
        b_ctor.fn.code[2].op != 0x7d || b_ctor.fn.code[2].operand != f_addr || b_ctor.fn.code[3].op != 0x2a)
        throw ParseError{5, native_ctor.il_offset, "invalid TypeHandle..ctor IL"};
    b_ctor.edges[2].op = Op::ValueTypeField;
    b_ctor.edges[2].tag = 2;  // TypeHandle.m_asTAddr
    b_ctor.complete = true;

    if (b_desc.fn.code.size() != 9 || b_desc.fn.code[0].op != 0x02 || b_desc.fn.code[1].op != 0x7b ||
        b_desc.fn.code[1].operand != f_addr || b_desc.fn.code[2].op != 0x18 || b_desc.fn.code[3].op != 0xd3 ||
        b_desc.fn.code[4].op != 0x5f || b_desc.fn.code[5].op != 0x16 || b_desc.fn.code[6].op != 0xd3 ||
        b_desc.fn.code[7].op != 0xfe03 || b_desc.fn.code[8].op != 0x2a)
        throw ParseError{5, is_desc.il_offset, "invalid TypeHandle.get_IsTypeDesc IL"};
    b_desc.edges[1].op = Op::ValueTypeField;
    b_desc.edges[1].tag = 2;
    b_desc.complete = true;

    if (b_as.fn.code.size() != 3 || b_as.fn.code[0].op != 0x02 || b_as.fn.code[1].op != 0x7b ||
        b_as.fn.code[1].operand != f_addr || b_as.fn.code[2].op != 0x2a)
        throw ParseError{5, as_table.il_offset, "invalid TypeHandle.AsMethodTable IL"};
    b_as.edges[1].op = Op::ValueTypeField;
    b_as.edges[1].tag = 2;
    b_as.complete = true;

    if (b_tbl.fn.code.size() != 7 || b_tbl.fn.code[0].op != 0x02 || b_tbl.fn.code[1].op != 0x7b ||
        b_tbl.fn.code[1].operand != f_flags || b_tbl.fn.code[2].op != 0x20 ||
        b_tbl.fn.code[2].operand != 0xc0000u || b_tbl.fn.code[3].op != 0x5f ||
        b_tbl.fn.code[4].op != 0x20 || b_tbl.fn.code[4].operand != 0x40000u ||
        b_tbl.fn.code[5].op != 0xfe01 || b_tbl.fn.code[6].op != 0x2a)
        throw ParseError{5, tbl_vt.il_offset, "invalid MethodTable.get_IsValueType IL"};
    b_tbl.edges[1].op = Op::ValueTypeField;
    b_tbl.edges[1].tag = 3;  // MethodTable.Flags
    b_tbl.complete = true;

    if (b_gc.fn.code.size() != 1 || b_gc.fn.code[0].op != 0x2a)
        throw ParseError{5, keep_alive.il_offset, "invalid GC.KeepAlive IL"};
    b_gc.complete = true;

    // RuntimeType.IsValueTypeImpl
    if (b_impl.fn.code.size() != 17 || b_impl.fn.code[1].operand != get_native.token ||
        b_impl.fn.code[4].operand != is_desc.token || b_impl.fn.code[5].op != 0x2c ||
        b_impl.fn.code[5].target != 11 || b_impl.fn.code[7].op != 0xd0 ||
        b_impl.fn.code[7].operand != vtype_tok || b_impl.fn.code[12].operand != as_table.token ||
        b_impl.fn.code[13].operand != tbl_vt.token || b_impl.fn.code[15].operand != keep_alive.token)
        throw ParseError{5, vt_impl.il_offset, "invalid RuntimeType.IsValueTypeImpl IL"};
    b_impl.edges[1] = {Op::ValueTypeQuery, &get_native, &b_native};
    b_impl.edges[4] = {Op::ValueTypeQuery, &is_desc, &b_desc};
    b_impl.edges[7].op = Op::Unreachable;
    b_impl.edges[8].op = Op::Unreachable;
    b_impl.edges[9].op = Op::Unreachable;
    b_impl.edges[12] = {Op::ValueTypeQuery, &as_table, &b_as};
    b_impl.edges[13] = {Op::ValueTypeQuery, &tbl_vt, &b_tbl};
    b_impl.edges[15] = {Op::ValueTypeQuery, &keep_alive, &b_gc};
    b_impl.complete = true;

    plan.value_type_root = &b_get;
    return b_get;
}

const Body& LinkedSequence::Graph::build_sz_contains(const Method& icoll_slot) {
    auto& plan = *contains_plan;
    const auto helper = find_core_type(core, "System", "SZArrayHelper");
    if (core.tables.get(2, helper & 0xffffffu, 0) != 0x100100u)
        throw ParseError{5, icoll_slot.signature_offset, "invalid SZArrayHelper flags"};
    const auto& method = find_core_method(core, helper, "Contains", {0x30, 1, 1, 2, 0x1e, 0}, 0x81);
    if (!method.rva || !method.il_size || method.il_size > 128 || method.local_count > 1 ||
        method.max_stack > 8 || method.has_sections)
        throw ParseError{5, method.signature_offset, "invalid SZArrayHelper.Contains body"};
    TypeNode i4;
    i4.kind = E::I4;
    metadata::validate_generic_method_constraints(core.pe, core.tables, method.token, {}, {i4});
    if (plan.core_bodies.size() >= 32) throw ParseError{7, method.il_offset, "contains core body limit"};
    auto& node = plan.core_bodies.emplace_back();
    auto& fn = node.fn;
    fn.origin = &core.image;
    fn.owner = helper;
    fn.method = &method;
    node.arguments.method = {tag()};
    decode(core, fn);
    decode_handlers(core, fn);
    if (!fn.handlers.empty()) throw ParseError{5, method.il_offset, "unexpected SZArrayHelper handler"};
    const auto scope = target.method_scope(method.token);
    node.edges.resize(fn.code.size());
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = node.edges[i];
        const auto reject = [&] { throw ParseError{5, method.il_offset + ins.il, "invalid SZArrayHelper.Contains IL"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            reject();
        switch (ins.op) {
        case 0x02: case 0x03: case 0x06: case 0x0a: case 0x16: case 0x2a: case 0xfe01: case 0xfe04: break;
        case 0x8e: case 0x69: edge.op = Op::ArrayAccess; break;
        case 0x28: {
            if (ins.operand >> 24 != 43) reject();
            auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand, scope);
            if (spec.method_token >> 24 != 6) reject();
            const auto& callee = core.image.methods.at((spec.method_token & 0xffffffu) - 1);
            if (callee.type == "System.Runtime.CompilerServices.Unsafe" && callee.name == "As") {
                if (spec.arguments.size() != 1 || spec.arguments[0].kind != E::SzArray ||
                    spec.arguments[0].children.size() != 1 || spec.arguments[0].children[0].kind != E::MethodVar ||
                    spec.arguments[0].children[0].variable) reject();
                spec.arguments[0].children[0].kind = E::I4;
                metadata::validate_generic_method_constraints(core.pe, core.tables, callee.token, {}, spec.arguments);
                edge.op = Op::AsArray;
                edge.method = &callee;
            } else if (callee.type == "System.Array" && callee.name == "IndexOf" && callee.parameter_count == 4) {
                if (spec.arguments.size() != 1 || spec.arguments[0].kind != E::MethodVar ||
                    spec.arguments[0].variable) reject();
                const LinkedTarget closed{&core.image, &callee, {{}, {tag()}}};
                plan.array_index_of = std::make_unique<LinkedListItem>(core, closed);
                cost += plan.array_index_of->bytes();
                edge.op = Op::ArraySearch;
                edge.method = &callee;
            } else reject();
            break;
        }
        default: reject();
        }
    }
    if (!plan.array_index_of) throw ParseError{5, method.il_offset, "missing SZArrayHelper.Contains IndexOf"};
    node.complete = true;
    cost += method.il_size;
    return node;
}

const Body& LinkedSequence::Graph::build_range_contains() {
    auto& plan = *contains_plan;
    const auto enumerable = linq.owners.at(nodes.front().fn.method->token);
    const auto owner = nested_iterator(linq, enumerable, "RangeIterator`1");
    const auto& method = projection_method(linq, owner, "Contains");
    if (method.flags != 0xc6 || method.impl_flags || !method.il_size || method.il_size > 128 ||
        method.local_count || method.max_stack > 8 || method.parameter_count != 1 || method.has_sections)
        throw ParseError{5, method.signature_offset, "invalid RangeIterator.Contains"};
    if (plan.linq_bodies.size() >= 64) throw ParseError{7, method.il_offset, "contains body limit"};
    auto& node = plan.linq_bodies.emplace_back();
    auto& fn = node.fn;
    fn.origin = &linq.image;
    fn.owner = owner;
    fn.method = &method;
    node.arguments.declaring = {tag()};
    decode(linq, fn);
    node.edges.resize(fn.code.size());
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = node.edges[i];
        const auto at = method.il_offset + ins.il;
        const auto reject = [&] { throw ParseError{5, at, "invalid RangeIterator.Contains IL"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation ||
            (ins.constraint && ins.op != 0x28)) reject();
        switch (ins.op) {
        case 0x02: case 0x03: case 0x2a: case 0xfe05: break;
        case 0x7b: {
            const auto field = projection_member(linq, method, ins.operand, true);
            const auto name = linq.tables.string(linq.tables.get(4, field & 0xffffffu, 1));
            if (linq.owners.at(field) != owner || name != "_start") reject();
            edge.op = Op::FirstField;
            break;
        }
        case 0x28: {
            if (ins.constraint) {
                bind(node, i, 3);
                if (edge.op != Op::Scalar) reject();
            } else if (ins.operand >> 24 == 43) {
                const auto call = linked_method_spec(linq, method, ins.operand, node.arguments, catalog);
                if (call.target_mvid != core.image.mvid || !call.declaring_arguments.empty() ||
                    call.arguments.size() != 1 || call.arguments[0].kind != E::I4) reject();
                const auto& cast = core.image.methods.at((call.method_token & 0xffffffu) - 1);
                if (cast.type != "System.UInt32" || cast.name != "CreateTruncating") reject();
                if (!plan.truncate_u32) {
                    plan.truncate_u32 = std::make_unique<LinkedScalarConversion>(
                        core, E::I4, E::U4, IntegerConversionMode::Truncating);
                    cost += plan.truncate_u32->bytes();
                }
                if (&plan.truncate_u32->method() != &cast) reject();
                edge.op = Op::TruncateU32;
                edge.method = &cast;
            } else if (ins.operand >> 24 == 10) {
                const auto token = projection_member(linq, method, ins.operand, false);
                const auto& count = projection_method(linq, owner, "get_Count");
                if (token != count.token) reject();
                edge.method = &count;
                edge.local = &partition_body(count, false);
                edge.op = Op::IndexedCall;
            } else reject();
            break;
        }
        default: reject();
        }
    }
    node.complete = true;
    cost += method.il_size;
    return node;
}

const Body& LinkedSequence::Graph::build_repeat_contains() {
    auto& plan = *contains_plan;
    const auto enumerable = linq.owners.at(nodes.front().fn.method->token);
    const auto owner = nested_iterator(linq, enumerable, "RepeatIterator`1");
    const auto iter_owner = nested_iterator(linq, enumerable, "Iterator`1");
    const auto& method = projection_method(linq, owner, "Contains");
    if (method.flags != 0xc6 || method.impl_flags || !method.il_size || method.il_size > 128 ||
        method.local_count || method.max_stack > 8 || method.parameter_count != 1 || method.has_sections)
        throw ParseError{5, method.signature_offset, "invalid RepeatIterator.Contains"};
    if (plan.linq_bodies.size() >= 64) throw ParseError{7, method.il_offset, "contains body limit"};
    auto& node = plan.linq_bodies.emplace_back();
    auto& fn = node.fn;
    fn.origin = &linq.image;
    fn.owner = owner;
    fn.method = &method;
    node.arguments.declaring = {tag()};
    decode(linq, fn);
    node.edges.resize(fn.code.size());
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = node.edges[i];
        const auto at = method.il_offset + ins.il;
        const auto reject = [&] { throw ParseError{5, at, "invalid RepeatIterator.Contains IL"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            reject();
        switch (ins.op) {
        case 0x02: case 0x03: case 0x2a: break;
        case 0x7b: {
            const auto field = projection_member(linq, method, ins.operand, true);
            const auto name = linq.tables.string(linq.tables.get(4, field & 0xffffffu, 1));
            if (linq.owners.at(field) != iter_owner || name != "_current") reject();
            edge.op = Op::FirstField;
            break;
        }
        case 0x28: case 0x6f:
            bind_comparer_call(node, i);
            break;
        default: reject();
        }
    }
    node.complete = true;
    cost += method.il_size;
    return node;
}

bool LinkedSequence::Graph::bind_comparer_call(Body& node, size_t index) {
    const auto& caller = *node.fn.method;
    const auto& ins = node.fn.code[index];
    auto& edge = node.edges[index];
    const auto at = caller.il_offset + ins.il;
    if (ins.operand >> 24 != 10) return false;
    const auto parent = linq.tables.get(10, ins.operand & 0xffffffu, 0);
    if ((parent & 7u) != 4) return false;
    const auto scope = source.method_scope(caller.token);
    const auto tspec = metadata::read_type_spec(linq.pe, linq.tables, 0x1b000000u | (parent >> 3), scope);
    if (tspec.type.kind != E::GenericInst || tspec.type.children.size() != 2 ||
        tspec.type.children[0].kind != E::Class ||
        !named(tspec.type.children[0].type_token, "System.Collections.Generic.EqualityComparer`1"))
        return false;
    const auto binding = metadata::resolve_method_identity(source, ins.operand, target, catalog, scope);
    if (binding.target_mvid != core.image.mvid || binding.declaring_module != catalog.find(core.pe, core.tables))
        return false;
    const auto& method = core.image.methods.at((binding.method_token & 0xffffffu) - 1);
    if (method.token != binding.method_token || method.type != "System.Collections.Generic.EqualityComparer`1")
        return false;
    ensure_comparer_plans();
    if (ins.op == 0x28 && method.name == "get_Default" && !method.parameter_count) {
        if (&method != &contains_plan->default_comparer->getter())
            throw ParseError{5, at, "wrong EqualityComparer.get_Default"};
        edge.op = Op::DefaultComparer;
        edge.method = &method;
        return true;
    }
    if (ins.op == 0x6f && method.name == "Equals" && method.parameter_count == 2) {
        edge.op = Op::ComparerEquals;
        edge.method = &contains_plan->comparer_equals->getter();
        return true;
    }
    throw ParseError{5, at, "unsupported EqualityComparer member"};
}

const Body& LinkedSequence::Graph::build_span_slice(const Method& method, bool ctor) {
    auto& plan = *contains_plan;
    if (ctor && plan.span_slice_ctor) return *plan.span_slice_ctor;
    if (!ctor && plan.span_slice) return *plan.span_slice;
    const auto owner = core.owners.at(method.token);
    if (method.type != "System.ReadOnlySpan`1" || !method.rva || !method.il_size || method.il_size > 128 ||
        method.has_sections || method.local_count)
        throw ParseError{5, method.signature_offset, "invalid ReadOnlySpan.Slice body"};
    if (plan.core_bodies.size() >= 32) throw ParseError{7, method.il_offset, "contains core body limit"};
    auto& body = plan.core_bodies.emplace_back();
    auto& fn = body.fn;
    fn.origin = &core.image;
    fn.owner = owner;
    fn.method = &method;
    body.arguments.declaring = {tag()};
    decode(core, fn);
    body.edges.resize(fn.code.size());
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = body.edges[i];
        const auto reject = [&] { throw ParseError{5, method.il_offset + ins.il, "invalid ReadOnlySpan.Slice IL"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            reject();
        switch (ins.op) {
        case 0x02: case 0x03: case 0x04: case 0x2a: case 0x36: case 0x58: case 0x6e: case 0xe0: break;
        case 0x7b: case 0x7d: {
            if (ctor != (ins.op == 0x7d)) reject();
            const auto tok = projection_member(core, method, ins.operand, true);
            if (core.owners.at(tok) != owner) reject();
            const auto name = core.tables.string(core.tables.get(4, tok & 0xffffffu, 1));
            if (name == "_length") edge.op = Op::SpanLength;
            else if (name == "_reference") edge.op = Op::SpanReference;
            else reject();
            break;
        }
        case 0x73: {
            if (ctor) reject();
            const auto tok = projection_member(core, method, ins.operand, false);
            const auto& callee = core.image.methods.at((tok & 0xffffffu) - 1);
            if (callee.name != ".ctor" || callee.parameter_count != 2 || core.owners.at(tok) != owner) reject();
            edge.op = Op::SpanSliceCtor;
            edge.method = &callee;
            edge.local = &build_span_slice(callee, true);
            break;
        }
        case 0x28: {
            if (ctor) reject();
            if (ins.operand >> 24 == 43) {
                const auto add = local_scalar_spec(core, method, ins.operand, body.arguments);
                if (!add.method || add.method->type != "System.Runtime.CompilerServices.Unsafe" ||
                    add.method->name != "Add") reject();
                edge.op = Op::SpanOffset;
                edge.method = add.method;
            } else if (ins.operand >> 24 == 6) {
                if (!i || fn.code[i - 1].op != 0x36 || fn.code[i - 1].target != i + 1) reject();
                const auto& fault = core.image.methods.at((ins.operand & 0xffffffu) - 1);
                if (fault.type != "System.ThrowHelper" || fault.name != "ThrowArgumentOutOfRangeException") reject();
                edge.op = Op::Unreachable;
            } else reject();
            break;
        }
        default: reject();
        }
    }
    body.complete = true;
    cost += method.il_size;
    if (ctor) plan.span_slice_ctor = &body;
    else plan.span_slice = &body;
    return body;
}

const Body& LinkedSequence::Graph::build_memory_index_of(const Method& method) {
    auto& plan = *contains_plan;
    if (plan.memory_index_of) return *plan.memory_index_of;
    if (method.type != "System.MemoryExtensions" || method.name != "IndexOf" || method.parameter_count != 3 ||
        !method.rva || !method.il_size || method.il_size > 512 || method.has_sections)
        throw ParseError{5, method.signature_offset, "invalid MemoryExtensions.IndexOf"};
    if (plan.core_bodies.size() >= 32) throw ParseError{7, method.il_offset, "contains core body limit"};
    auto& body = plan.core_bodies.emplace_back();
    auto& fn = body.fn;
    fn.origin = &core.image;
    fn.owner = core.owners.at(method.token);
    fn.method = &method;
    body.arguments.method = {tag()};
    decode(core, fn);
    body.edges.resize(fn.code.size());
    const auto scope = target.method_scope(method.token);
    const auto* expected_span = plan.array_index_of ? plan.array_index_of->span_index_method() : nullptr;
    if (!expected_span) throw ParseError{5, method.il_offset, "missing SpanHelpers.IndexOfValueType"};
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = body.edges[i];
        const auto at = method.il_offset + ins.il;
        const auto reject = [&] { throw ParseError{5, at, "invalid MemoryExtensions.IndexOf IL"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            reject();
        switch (ins.op) {
        case 0x02: case 0x03: case 0x04: case 0x0f: case 0x17: case 0x18: case 0x1a: case 0x1e:
        case 0x2a: case 0x2c: case 0x33: case 0x39: case 0x40: break;
        case 0xd0: case 0xfe1c: {
            const auto spec = metadata::read_type_spec(core.pe, core.tables, ins.operand, scope);
            if (spec.type.kind != E::MethodVar || spec.type.variable) reject();
            edge.tag = tag();
            break;
        }
        case 0x28: {
            if (ins.operand >> 24 == 6) {
                const auto& callee = core.image.methods.at((ins.operand & 0xffffffu) - 1);
                edge.method = &callee;
                if (callee.type == "System.Type" && callee.name == "GetTypeFromHandle") {
                    edge.op = Op::FromHandle;
                } else if (callee.type == "System.Type" && callee.name == "get_IsValueType") {
                    edge.op = Op::ValueTypeQuery;
                    edge.local = &build_contains_value_type();
                } else reject();
            } else if (ins.operand >> 24 == 43) {
                const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand, scope);
                if (spec.method_token >> 24 != 6) reject();
                const auto& callee = core.image.methods.at((spec.method_token & 0xffffffu) - 1);
                edge.method = &callee;
                if (callee.type == "System.Runtime.CompilerServices.RuntimeHelpers" &&
                    callee.name == "IsBitwiseEquatable") {
                    edge.op = Op::IsBitwise;
                } else if (callee.type == "System.Runtime.InteropServices.MemoryMarshal" &&
                           callee.name == "GetReference") {
                    edge.op = Op::Reference;
                } else if (callee.type == "System.Runtime.CompilerServices.Unsafe" && callee.name == "As") {
                    edge.op = Op::SpanCast;
                } else if (callee.type == "System.Runtime.CompilerServices.Unsafe" && callee.name == "BitCast") {
                    edge.op = Op::SpanCast;
                } else if (callee.type == "System.SpanHelpers" && callee.name == "IndexOfValueType") {
                    if (spec.arguments.size() == 1 && spec.arguments[0].kind == E::I4) {
                        if (&callee != expected_span) reject();
                        edge.op = Op::SpanHelpersIndex;
                    } else edge.op = Op::Unreachable;
                } else if (callee.type == "System.MemoryExtensions" &&
                           callee.name.find("IndexOf") != std::string::npos) {
                    edge.op = Op::Unreachable;
                } else reject();
            } else if (ins.operand >> 24 == 10) {
                const auto row = ins.operand & 0xffffffu;
                const auto name = core.tables.string(core.tables.get(10, row, 1));
                if (name == "get_Default") {
                    edge.op = Op::Unreachable;
                } else if (name == "get_Length") {
                    const auto tok = projection_member(core, method, ins.operand, false);
                    const auto& callee = core.image.methods.at((tok & 0xffffffu) - 1);
                    if (callee.type != "System.ReadOnlySpan`1" || callee.name != "get_Length") reject();
                    edge.op = Op::Length;
                    edge.method = &callee;
                } else reject();
            } else reject();
            break;
        }
        default: reject();
        }
    }
    body.complete = true;
    cost += method.il_size;
    plan.memory_index_of = &body;
    return body;
}

const Body& LinkedSequence::Graph::build_contains_iterate(const Method& method) {
    auto& plan = *contains_plan;
    for (const auto& prior : plan.linq_bodies)
        if (prior.fn.method == &method) return prior;
    if (plan.linq_bodies.size() >= 64) throw ParseError{7, method.il_offset, "contains body limit"};
    if (!linked_static_body(method) || method.name != "ContainsIterate" || method.parameter_count != 3 ||
        method.il_size > 512)
        throw ParseError{5, method.signature_offset, "invalid ContainsIterate"};
    auto& node = plan.linq_bodies.emplace_back();
    auto& fn = node.fn;
    fn.origin = &linq.image;
    fn.owner = linq.owners.at(method.token);
    fn.method = &method;
    node.arguments.method = {tag()};
    decode(linq, fn);
    decode_handlers(linq, fn);
    if (fn.handlers.size() != 2) throw ParseError{5, method.il_offset, "invalid ContainsIterate handlers"};
    for (const auto& h : fn.handlers) {
        if (h.fault || h.catch_type || h.filter != UINT32_MAX || h.end != h.handler ||
            h.handler_end <= h.handler || h.handler_end >= fn.code.size() ||
            fn.code[h.handler_end - 1].op != 0xdc)
            throw ParseError{5, method.il_offset, "invalid ContainsIterate cleanup"};
    }
    node.edges.resize(fn.code.size());
    const auto scope = source.method_scope(method.token);
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = node.edges[i];
        const auto at = method.il_offset + ins.il;
        const auto reject = [&] { throw ParseError{5, at, "invalid ContainsIterate IL"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            reject();
        switch (ins.op) {
        case 0x02: case 0x03: case 0x04: case 0x06: case 0x07: case 0x08: case 0x09:
        case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x10:
        case 0x16: case 0x17: case 0x2a: case 0x2b: case 0x2c: case 0x2d: case 0xdc: case 0xde: break;
        case 0xd0:
            edge.tag = element(node, ins.operand);
            break;
        case 0x28: case 0x6f: {
            if (bind_comparer_call(node, i)) break;
            const auto binding = metadata::resolve_method_identity(source, ins.operand, target, catalog, scope);
            if (binding.target_mvid != core.image.mvid || binding.declaring_module != catalog.find(core.pe, core.tables))
                reject();
            const auto& callee = core.image.methods.at((binding.method_token & 0xffffffu) - 1);
            edge.method = &callee;
            if (callee.type == "System.Type" && callee.name == "get_IsValueType") {
                edge.op = Op::ValueTypeQuery;
                edge.local = &build_contains_value_type();
            } else if (callee.type == "System.Collections.Generic.IEqualityComparer`1" && callee.name == "Equals") {
                // Only reachable for reference types or non-null custom comparer.
                edge.op = Op::Unreachable;
            } else {
                edge.op = service(callee);
            }
            break;
        }
        default: reject();
        }
    }
    node.complete = true;
    cost += method.il_size;
    return node;
}

const Body& LinkedSequence::Graph::build_skip_take_contains(const Method& method) {
    auto& plan = *contains_plan;
    for (const auto& prior : plan.linq_bodies)
        if (prior.fn.method == &method) return prior;
    if (plan.linq_bodies.size() >= 64) throw ParseError{7, method.il_offset, "contains body limit"};
    const auto owner = linq.owners.at(method.token);
    const auto owner_name = projection_type(linq, owner);
    const bool select_iter = owner_name == "IListSkipTakeSelectIterator`2";
    const auto arity = select_iter ? 2u : 1u;
    auto& node = plan.linq_bodies.emplace_back();
    auto& fn = node.fn;
    fn.origin = &linq.image;
    fn.owner = owner;
    fn.method = &method;
    node.arguments.declaring.assign(arity, tag());
    decode(linq, fn);
    decode_handlers(linq, fn);
    if (!fn.handlers.empty()) throw ParseError{5, method.il_offset, "unexpected SkipTake Contains handler"};
    node.edges.resize(fn.code.size());
    const auto scope = source.method_scope(method.token);
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = node.edges[i];
        const auto at = method.il_offset + ins.il;
        const auto reject = [&] { throw ParseError{5, at, "invalid SkipTake Contains IL"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            reject();
        switch (ins.op) {
        case 0x02: case 0x03: case 0x04: case 0x06: case 0x07: case 0x08: case 0x09:
        case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x11: case 0x12: case 0x13:
        case 0x14: case 0x15: case 0x16: case 0x17: case 0x2a: case 0x2b: case 0x2c:
        case 0x2f: case 0x30: case 0x32: case 0x33: case 0x58: case 0x59: case 0xfe01: case 0xfe04: break;
        case 0x7b: {
            const auto field = projection_member(linq, method, ins.operand, true);
            const auto name = linq.tables.string(linq.tables.get(4, field & 0xffffffu, 1));
            if (linq.owners.at(field) != owner) reject();
            if (name == "_source") edge.op = Op::IteratorSource;
            else if (name == "_selector" && select_iter) edge.op = Op::IteratorSelector;
            else if (name == "_minIndexInclusive") edge.op = Op::SkipTakeMin;
            else if (name == "_maxIndexInclusive") edge.op = Op::SkipTakeMax;
            else reject();
            break;
        }
        case 0x28: case 0x6f: {
            if (bind_comparer_call(node, i)) break;
            if (ins.operand >> 24 == 43) {
                const auto spec = metadata::read_method_spec(linq.pe, linq.tables, ins.operand, scope);
                if (spec.method_token >> 24 == 6) {
                    const auto& callee = linq.image.methods.at((spec.method_token & 0xffffffu) - 1);
                    if (callee.name == "TryGetSpan") {
                        if (!plan.skip_take_span) {
                            plan.skip_take_span = std::make_unique<LinkedTrySpan>(
                                linq, core, method, ins.operand, node.arguments);
                            cost += plan.skip_take_span->target().il_size;
                        }
                        edge.op = Op::TrySpan;
                        edge.method = &callee;
                        break;
                    }
                    reject();
                }
                const auto call = linked_method_spec(linq, method, ins.operand, node.arguments, catalog);
                if (call.target_mvid != core.image.mvid) reject();
                const auto& callee = core.image.methods.at((call.method_token & 0xffffffu) - 1);
                if (callee.type == "System.MemoryExtensions" && callee.name == "IndexOf" &&
                    callee.parameter_count == 3) {
                    edge.op = Op::SpanIndexOf;
                    edge.method = &callee;
                    edge.local = &build_memory_index_of(callee);
                    break;
                }
                reject();
            }
            if (ins.operand >> 24 != 10) reject();
            const auto parent = linq.tables.get(10, ins.operand & 0xffffffu, 0);
            if ((parent & 7u) == 4) {
                const auto tspec = metadata::read_type_spec(linq.pe, linq.tables, 0x1b000000u | (parent >> 3), scope);
                const auto& parts = tspec.type.children;
                if (tspec.type.kind == E::GenericInst && !parts.empty() && parts[0].type_token >> 24 == 2 &&
                    parts[0].type_token == owner) {
                    const auto tok = projection_member(linq, method, ins.operand, false);
                    const auto& callee = linq.image.methods.at((tok & 0xffffffu) - 1);
                    edge.op = Op::SkipTakeHelper;
                    edge.method = &callee;
                    edge.local = &build_skip_take_contains(callee);
                    break;
                }
            }
            const auto binding = metadata::resolve_method_identity(source, ins.operand, target, catalog, scope);
            if (binding.target_mvid != core.image.mvid || binding.declaring_module != catalog.find(core.pe, core.tables))
                reject();
            const auto& callee = core.image.methods.at((binding.method_token & 0xffffffu) - 1);
            edge.method = &callee;
            if (callee.type == "System.Math" && callee.name == "Min" && callee.parameter_count == 2) {
                edge.op = Op::MathMin;
                edge.local = &build_math_min();
            } else if (callee.type == "System.ReadOnlySpan`1" && callee.name == "Slice" &&
                       callee.parameter_count == 2) {
                edge.op = Op::SpanSlice;
                edge.local = &build_span_slice(callee, false);
            } else if (callee.type == "System.Collections.Generic.ICollection`1" ||
                       callee.type == "System.Collections.Generic.IList`1") {
                bind_index(node, i);
            } else {
                edge.op = service(callee);
            }
            break;
        }
        default: reject();
        }
    }
    node.complete = true;
    cost += method.il_size;
    return node;
}

const Body& LinkedSequence::Graph::build_contains_override(const Method& method) {
    auto& plan = *contains_plan;
    for (const auto& prior : plan.linq_bodies)
        if (prior.fn.method == &method) return prior;
    const auto owner = linq.owners.at(method.token);
    const auto name = projection_type(linq, owner);
    const bool base_iter = name == "Iterator`1";
    const bool nested = projection_wrapper(name);
    const bool fused = name == "ArrayWhereSelectIterator`2" || name == "ListWhereSelectIterator`2";
    const bool helper = fused && (method.flags & 0x10u);
    const bool list_where = name == "ListWhereIterator`1";
    const bool list_select = name == "ListSelectIterator`2";
    const bool list_fused = name == "ListWhereSelectIterator`2";
    const bool select = fused || name == "ArraySelectIterator`2" || list_select ||
                        name == "IEnumerableWhereSelectIterator`2";
    const auto arity = select ? 2u : 1u;
    if (plan.linq_bodies.size() >= 64 || method.il_size > 1024 || method.max_stack > 16 || method.local_count > 16)
        throw ParseError{7, method.il_offset, "Contains override limit"};
    const bool has_eh = nested || list_where;
    if (!method.il_size || method.impl_flags || method.has_sections != has_eh || source.type_arity(owner) != arity)
        throw ParseError{5, method.signature_offset, "wrong Contains override"};
    auto& body = plan.linq_bodies.emplace_back();
    auto& fn = body.fn;
    fn.origin = &linq.image;
    fn.owner = owner;
    fn.method = &method;
    body.arguments.declaring.assign(arity, tag());
    decode(linq, fn);
    decode_handlers(linq, fn);
    if (has_eh) {
        if (fn.handlers.size() != 1) throw ParseError{5, method.il_offset, "missing Contains override cleanup"};
        const auto& h = fn.handlers.front();
        if (h.fault || h.catch_type || h.filter != UINT32_MAX || h.end != h.handler ||
            h.handler_end <= h.handler || h.handler_end >= fn.code.size() ||
            fn.code[h.handler_end - 1].op != 0xdc)
            throw ParseError{5, method.il_offset, "wrong Contains override cleanup"};
    }
    body.edges.resize(fn.code.size());
    const auto scope = source.method_scope(method.token);
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = body.edges[i];
        const auto at = method.il_offset + ins.il;
        const auto reject = [&] { throw ParseError{5, at, "invalid Contains override IL"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation ||
            (ins.constraint && !(list_where && ins.op == 0x6f))) reject();
        switch (ins.op) {
        case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07: case 0x08: case 0x09:
        case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x12: case 0x14: case 0x16: case 0x17:
        case 0x2a: case 0x2b: case 0x2c: case 0x2d: case 0x32: case 0x58: case 0x69: case 0x8e: break;
        case 0xdc: case 0xde:
            if (!has_eh) reject();
            break;
        case 0x7b:
            if (helper || base_iter) reject();
            projection_field(linq, body, i, 3);
            if (edge.op != Op::IteratorSource && edge.op != Op::IteratorSelector && edge.op != Op::IteratorPredicate)
                reject();
            break;
        case 0xa3: case 0x71: {
            const auto spec = metadata::read_type_spec(linq.pe, linq.tables, ins.operand, {arity, 0});
            if (spec.type.kind != E::Var || spec.type.variable != 0) reject();
            if (ins.op == 0x71) edge.tag = tag();
            break;
        }
        case 0x28: case 0x6f: {
            if (ins.constraint && list_where) {
                const auto binding = metadata::resolve_method_identity(source, ins.operand, target, catalog, scope);
                if (binding.target_mvid != core.image.mvid) reject();
                const auto& callee = core.image.methods.at((binding.method_token & 0xffffffu) - 1);
                if (callee.type != "System.IDisposable" || callee.name != "Dispose") reject();
                if (!direct.dispose) bind_list_slots(0x02000000u | plan.list_type_rid);
                edge.op = Op::ListEnumeratorDispose;
                edge.method = direct.dispose->fn.method;
                edge.local = direct.dispose;
                break;
            }
            if (base_iter && ins.op == 0x28 && ins.operand >> 24 == 43) {
                const auto spec = metadata::read_method_spec(linq.pe, linq.tables, ins.operand, scope);
                if (spec.method_token >> 24 != 6) reject();
                const auto& callee = linq.image.methods.at((spec.method_token & 0xffffffu) - 1);
                if (callee.name != "ContainsIterate") reject();
                edge.op = Op::Local;
                edge.method = &callee;
                edge.local = &build_contains_iterate(callee);
                break;
            }
            if (bind_comparer_call(body, i)) break;
            if (list_select && ins.op == 0x6f) {
                // Ensure List<T> get_Count and get_Item are bound in indexes.
                if (select_accessor(body, i)) break;
            }
            if (list_where && (ins.op == 0x6f || ins.op == 0x28)) {
                const auto binding = metadata::resolve_method_identity(source, ins.operand, target, catalog, scope);
                if (binding.target_mvid == core.image.mvid) {
                    const auto& callee = core.image.methods.at((binding.method_token & 0xffffffu) - 1);
                    if (callee.type == "System.Collections.Generic.List`1" && callee.name == "GetEnumerator") {
                        edge.op = Op::ListCall;
                        edge.method = &callee;
                        edge.local = &build_projection(core, callee, 3);
                        plan.list_enum_get = edge.local;
                        break;
                    }
                    if (callee.type == "System.Collections.Generic.List`1+Enumerator" &&
                        (callee.name == "MoveNext" || callee.name == "get_Current")) {
                        edge.op = Op::ListCall;
                        edge.method = &callee;
                        edge.local = &build_projection(core, callee, 3);
                        break;
                    }
                }
            }
            if (fused && ins.op == 0x28) {
                // ArrayWhereSelect::Contains / ListWhereSelect::Contains -> AsSpan / op_Implicit / static Contains / get_Item / get_Length
                if (!helper && ins.operand >> 24 == 10) {
                    const auto parent = linq.tables.get(10, ins.operand & 0xffffffu, 0);
                    if ((parent & 7u) == 4) {
                        const auto tspec = metadata::read_type_spec(linq.pe, linq.tables, 0x1b000000u | (parent >> 3), scope);
                        if (tspec.type.kind == E::GenericInst && !tspec.type.children.empty() &&
                            tspec.type.children[0].kind == E::Class &&
                            tspec.type.children[0].type_token >> 24 == 2 &&
                            projection_type(linq, tspec.type.children[0].type_token) == "ArrayWhereSelectIterator`2") {
                            const auto tok = projection_member(linq, method, ins.operand, false);
                            const auto& shared = linq.image.methods.at((tok & 0xffffffu) - 1);
                            if (shared.name != "Contains" || !(shared.flags & 0x10u) || shared.parameter_count != 4)
                                reject();
                            if (!plan.span_contains) plan.span_contains = &build_contains_override(shared);
                            edge.op = Op::Local;
                            edge.method = &shared;
                            edge.local = plan.span_contains;
                            break;
                        }
                    }
                }
                filter_span_call(body, i, list_fused, !helper);
                break;
            }
            projection_call(body, i, 3);
            if (edge.op != Op::Invoke && (!nested || (edge.op != Op::GetEnumerator && edge.op != Op::Current &&
                edge.op != Op::MoveNext && edge.op != Op::Dispose))) reject();
            break;
        }
        default: reject();
        }
    }
    body.complete = true;
    cost += method.il_size;
    return body;
}

void LinkedSequence::Graph::bind_contains(const Method& method) {
    contains_lookup = true;
    size_switch = true;
    contains_plan = std::make_unique<ContainsPlan>();
    auto& plan = *contains_plan;
    plan.has_collections = catalog.has_simple_name("System.Collections");
    plan.has_interop = catalog.has_simple_name("System.Runtime.InteropServices");
    plan.list_type_rid = find_core_type(core, "System.Collections.Generic", "List`1") & 0xffffffu;

    // Build Enumerable.Contains<TSource>(IEnumerable<TSource>, TSource) as nodes.front().
    if (!linked_static_body(method) || method.parameter_count != 2 || method.il_size > 256 || method.has_sections)
        throw ParseError{5, method.signature_offset, "invalid Enumerable.Contains"};
    auto& node = nodes.emplace_back();
    auto& fn = node.fn;
    fn.origin = &linq.image;
    fn.owner = linq.owners.at(method.token);
    fn.method = &method;
    node.arguments.method = {tag()};
    decode(linq, fn);
    node.edges.resize(fn.code.size());
    const auto scope = source.method_scope(method.token);
    const auto enumerable = fn.owner;
    const auto iter_type = nested_iterator(linq, enumerable, "Iterator`1");

    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = node.edges[i];
        const auto at = method.il_offset + ins.il;
        const auto reject = [&] { throw ParseError{5, at, "invalid Enumerable.Contains IL"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            reject();
        switch (ins.op) {
        case 0x02: case 0x03: case 0x06: case 0x07: case 0x0a: case 0x0b:
        case 0x14: case 0x1f: case 0x2a: case 0x2c: case 0x2d: break;
        case 0x75: {
            const auto tspec = metadata::read_type_spec(linq.pe, linq.tables, ins.operand, scope);
            const auto& args = tspec.type.children;
            if (tspec.type.kind != E::GenericInst || args.size() != 2 || args[0].kind != E::Class ||
                args[1].kind != E::MethodVar || args[1].variable) reject();
            if (named(args[0].type_token, "System.Collections.Generic.ICollection`1"))
                edge.op = Op::ContainsCollection;
            else if (args[0].type_token == iter_type)
                edge.op = Op::ContainsIterator;
            else reject();
            edge.tag = ins.operand;
            break;
        }
        case 0x28: case 0x6f: {
            if (ins.operand >> 24 == 6) {
                const auto& callee = linq.image.methods.at((ins.operand & 0xffffffu) - 1);
                edge.method = &callee;
                if (callee.name == "get_IsSizeOptimized" && callee.type == method.type) {
                    edge.op = Op::Local;
                    edge.local = &build_projection(linq, callee, 2);
                } else if (callee.name == "ThrowArgumentNullException") {
                    edge.op = Op::Local;
                    edge.local = &build(callee, {}, 2);
                } else reject();
            } else if (ins.operand >> 24 == 43) {
                const auto spec = metadata::read_method_spec(linq.pe, linq.tables, ins.operand, scope);
                if (spec.method_token >> 24 != 6) reject();
                const auto& callee = linq.image.methods.at((spec.method_token & 0xffffffu) - 1);
                if (callee.name != "ContainsIterate") reject();
                edge.op = Op::Local;
                edge.method = &callee;
                edge.local = &build_contains_iterate(callee);
            } else if (ins.operand >> 24 == 10 && ins.op == 0x6f) {
                const auto parent = linq.tables.get(10, ins.operand & 0xffffffu, 0);
                if ((parent & 7u) != 4) reject();
                const auto tspec = metadata::read_type_spec(linq.pe, linq.tables, 0x1b000000u | (parent >> 3), scope);
                const auto& args = tspec.type.children;
                if (tspec.type.kind != E::GenericInst || args.size() != 2 || args[0].kind != E::Class) reject();
                if (named(args[0].type_token, "System.Collections.Generic.ICollection`1")) {
                    const auto binding = metadata::resolve_method_identity(source, ins.operand, target, catalog, scope);
                    if (binding.target_mvid != core.image.mvid) reject();
                    const auto& slot = core.image.methods.at((binding.method_token & 0xffffffu) - 1);
                    if (slot.name != "Contains" || slot.parameter_count != 1) reject();
                    plan.icoll_contains = &slot;
                    plan.sz_contains = &build_sz_contains(slot);
                    // Bind List<Int32>::Contains directly from CoreLib via list_interface::resolve_slot.
                    const auto iface = core.owners.at(slot.token);
                    const auto list_tok = list_interface::resolve_slot(
                        linq, ins.operand, core, iface & 0xffffffu, plan.list_type_rid);
                    const auto& list_m = core.image.methods.at((list_tok & 0xffffffu) - 1);
                    const LinkedTarget list_closed{&core.image, &list_m, {{tag()}, {}}};
                    plan.list_contains = std::make_unique<LinkedListItem>(core, list_closed);
                    cost += plan.list_contains->bytes();
                    plan.range_contains = &build_range_contains();
                    plan.repeat_contains = &build_repeat_contains();
                    // IListSkipTakeIterator implements ICollection<T> (via IList<T>).
                    if (plan.has_collections && plan.has_interop) {
                        const auto st_owner = nested_iterator(linq, enumerable, "IListSkipTakeIterator`1");
                        const auto& st_m = projection_method(linq, st_owner, "Contains");
                        plan.skip_take_list_contains = &build_skip_take_contains(st_m);
                    }
                    edge.op = Op::ContainsCollectionDispatch;
                    edge.method = &slot;
                } else if (args[0].type_token == iter_type) {
                    const auto tok = projection_member(linq, method, ins.operand, false);
                    const auto& slot = linq.image.methods.at((tok & 0xffffffu) - 1);
                    if (slot.name != "Contains" || slot.parameter_count != 1) reject();
                    plan.iter_contains = &slot;
                    plan.iter_contains_base = &build_contains_override(slot);
                    // Bind overrides for all deferred Where/Select/SkipTake iterators.
                    const auto bind_ov = [&](std::string_view type_name, bool need_col, bool need_interop) {
                        const auto rec = nested_iterator(linq, enumerable, type_name);
                        auto& entry = plan.overrides[rec];
                        if (type_name == "IEnumerableSkipTakeIterator`1") {
                            entry.method = &slot;
                            entry.op = Op::ContainsOverride;
                            entry.local = plan.iter_contains_base;
                            return;
                        }
                        const auto& impl = projection_method(linq, rec, "Contains");
                        entry.method = &impl;
                        entry.op = Op::ContainsOverride;
                        if ((need_col && !plan.has_collections) || (need_interop && !plan.has_interop)) return;
                        if (type_name == "IListSkipTakeSelectIterator`2") {
                            entry.local = &build_skip_take_contains(impl);
                        } else {
                            // ListSelectIterator::Contains needs indexes->count/item for List<T>.
                            if (type_name == "ListSelectIterator`2" && (!indexes || !indexes->reader)) {
                                // Ensure IList<T> get_Count & get_Item are bound if not already via IListSkipTakeIterator.
                                const auto st_owner = nested_iterator(linq, enumerable, "IListSkipTakeSelectIterator`2");
                                const auto& st_m = projection_method(linq, st_owner, "Contains");
                                (void)build_skip_take_contains(st_m);
                            }
                            entry.local = &build_contains_override(impl);
                        }
                    };
                    bind_ov("ArrayWhereSelectIterator`2", false, false);
                    bind_ov("ListWhereSelectIterator`2", true, true);
                    bind_ov("ArrayWhereIterator`1", false, false);
                    bind_ov("ListWhereIterator`1", true, false);
                    bind_ov("IEnumerableWhereIterator`1", false, false);
                    bind_ov("ArraySelectIterator`2", false, false);
                    bind_ov("ListSelectIterator`2", true, false);
                    bind_ov("IEnumerableWhereSelectIterator`2", false, false);
                    bind_ov("IListSkipTakeSelectIterator`2", false, false);
                    bind_ov("IEnumerableSkipTakeIterator`1", false, false);
                    edge.op = Op::ContainsIteratorDispatch;
                    edge.method = &slot;
                } else reject();
            } else reject();
            break;
        }
        default: reject();
        }
    }
    if (!plan.icoll_contains || !plan.iter_contains || !plan.sz_contains || !plan.list_contains)
        throw ParseError{5, method.il_offset, "incomplete Enumerable.Contains graph"};
    node.complete = true;
    cost += method.il_size;
}
