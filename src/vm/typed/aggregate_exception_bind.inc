// Included by src/vm/typed/exception_extra.cpp inside namespace novaclr::vm::typed.
namespace aggregate_bind {

using metadata::ElementType;
using metadata::MethodSignatureReader;
using metadata::MethodSignatureTree;
using metadata::ParseError;
using metadata::PeView;
using metadata::Tables;
using metadata::TypeNode;
using MethodId = AggregateProgram::MethodId;
using FieldId = AggregateProgram::FieldId;
using ServiceId = AggregateProgram::ServiceId;
using TypeRole = AggregateProgram::TypeRole;
using EdgeKind = AggregateProgram::EdgeKind;
using Edge = AggregateProgram::Edge;

constexpr std::string_view runtime_identity =
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

[[noreturn]] void reject(const char* reason, int32_t status = 5) {
    throw ParseError{status, 0, reason};
}

void require(bool ok, const char* reason, int32_t status = 5) {
    if (!ok) reject(reason, status);
}

bool exact_type(const Tables& tables, uint32_t token, std::string_view ns, std::string_view name) {
    const auto row = token & 0xffffffu;
    return (token >> 24) == 2 && row && row <= tables.count(2) &&
           tables.string(tables.get(2, row, 2)) == ns &&
           tables.string(tables.get(2, row, 1)) == name;
}

uint32_t find_type(const Tables& tables, std::string_view ns, std::string_view name,
                   uint32_t required_flags = 0, uint32_t flag_mask = 0) {
    uint32_t found = 0;
    for (uint32_t row = 1; row <= tables.count(2); ++row) {
        if (tables.string(tables.get(2, row, 1)) != name ||
            tables.string(tables.get(2, row, 2)) != ns) continue;
        if (flag_mask && (tables.get(2, row, 0) & flag_mask) != required_flags)
            reject("aggregate: unexpected CoreLib type flags");
        require(!found, "aggregate: ambiguous CoreLib type");
        found = 0x02000000u | row;
    }
    require(found != 0, "aggregate: missing CoreLib type");
    return found;
}

uint32_t method_owner(const Tables& tables, uint32_t token) {
    const auto first = (token >> 24) == 4 ? 4u : 5u;
    const auto rid = token & 0xffffffu;
    uint32_t lo = 1, hi = tables.count(2) + 1;
    while (lo < hi) {
        const auto mid = lo + (hi - lo) / 2;
        if (tables.get(2, mid, first) <= rid) lo = mid + 1;
        else hi = mid;
    }
    return lo == 1 ? 0u : (0x02000000u | (lo - 1));
}

bool is_local_class(const TypeNode& node, uint32_t def_token) {
    return node.kind == ElementType::Class && node.type_token == def_token && node.children.empty();
}

bool is_local_value(const TypeNode& node, uint32_t def_token) {
    return node.kind == ElementType::ValueType && node.type_token == def_token && node.children.empty();
}

bool is_szarray_of_class(const TypeNode& node, uint32_t def_token) {
    return node.kind == ElementType::SzArray && node.children.size() == 1 &&
           is_local_class(node.children[0], def_token);
}

bool is_generic_class(const TypeNode& node, uint32_t def_token, size_t arity) {
    return node.kind == ElementType::GenericInst && node.children.size() == arity + 1 &&
           is_local_class(node.children[0], def_token);
}

bool is_generic_value(const TypeNode& node, uint32_t def_token, size_t arity) {
    return node.kind == ElementType::GenericInst && node.children.size() == arity + 1 &&
           is_local_value(node.children[0], def_token);
}

bool is_span_char(const TypeNode& node, uint32_t span_type) {
    return is_generic_value(node, span_type, 1) && node.children[1].kind == ElementType::Char;
}

bool is_char_array(const TypeNode& node) {
    return node.kind == ElementType::SzArray && node.children.size() == 1 &&
           node.children[0].kind == ElementType::Char;
}

bool is_var0(const TypeNode& node) {
    return node.kind == ElementType::Var && node.variable == 0 && node.children.empty();
}

bool is_mvar0(const TypeNode& node) {
    return node.kind == ElementType::MethodVar && node.variable == 0 && node.children.empty();
}

bool verify_facade_forwarder(const metadata::Image& facade, std::string_view ns, std::string_view name) {
    const PeView pe(facade.bytes);
    const Tables tables(pe);
    if (metadata::token_identity(pe, tables) != runtime_identity) return false;
    for (uint32_t row = 1; row <= tables.count(39); ++row) {
        const auto flags = tables.get(39, row, 0);
        if ((flags & 0x00200000u) == 0) continue;
        if (tables.string(tables.get(39, row, 2)) != name ||
            tables.string(tables.get(39, row, 3)) != ns) continue;
        const auto impl = tables.get(39, row, 4);
        if ((impl & 3u) != 1u) return false;
        const auto aref = impl >> 2;
        if (!aref || aref > tables.count(35)) return false;
        return metadata::read_assembly_ref(pe, tables, aref) == linked_core_identity;
    }
    return false;
}

void read_enum_constants(const PeView& pe, const Tables& tables, uint32_t enum_type,
                         std::map<int32_t, std::u16string>& out) {
    const auto rid = enum_type & 0xffffffu;
    const auto start = tables.get(2, rid, 4);
    const auto end = rid == tables.count(2) ? tables.count(4) + 1 : tables.get(2, rid + 1, 4);
    std::map<uint32_t, std::string_view> fields;
    for (uint32_t row = start; row < end; ++row) {
        const auto flags = tables.get(4, row, 0);
        if ((flags & 0x50u) == 0x50u) { // Static | Literal
            fields.emplace(row, tables.string(tables.get(4, row, 1)));
        }
    }
    for (uint32_t row = 1; row <= tables.count(11); ++row) {
        const auto parent = tables.get(11, row, 1);
        if ((parent & 3u) != 0u) continue; // HasConstant tag 0 = Field
        const auto frow = parent >> 2;
        const auto it = fields.find(frow);
        if (it == fields.end()) continue;
        const auto type = tables.get(11, row, 0);
        if (type != 0x08u) continue; // ELEMENT_TYPE_I4
        const auto range = tables.blob(tables.get(11, row, 2));
        if (range.size != 4) continue;
        metadata::ByteReader reader(pe.bytes(), range);
        const int32_t val = static_cast<int32_t>(reader.read32(range.offset));
        out.emplace(val, std::u16string(it->second.begin(), it->second.end()));
    }
}

uint32_t find_field(const Tables& tables, const MethodSignatureReader& reader, uint32_t owner,
                    std::string_view name, uint32_t expected_flags,
                    const std::function<bool(const TypeNode&)>& check_type) {
    const auto rid = owner & 0xffffffu;
    const auto start = tables.get(2, rid, 4);
    const auto end = rid == tables.count(2) ? tables.count(4) + 1 : tables.get(2, rid + 1, 4);
    uint32_t found = 0;
    for (uint32_t row = start; row < end; ++row) {
        if (tables.string(tables.get(4, row, 1)) != name) continue;
        require(tables.get(4, row, 0) == expected_flags, "aggregate: unexpected CoreLib field flags");
        const auto sig = reader.read_field(0x04000000u | row);
        require(check_type(sig.type), "aggregate: unexpected CoreLib field type");
        require(!found, "aggregate: ambiguous CoreLib field");
        found = 0x04000000u | row;
    }
    require(found != 0, "aggregate: missing CoreLib field");
    return found;
}

const metadata::Method& find_method(const metadata::Image& core, const Tables& tables,
                                    const MethodSignatureReader& reader, uint32_t owner,
                                    std::string_view name, uint16_t required_flags, uint16_t flag_mask,
                                    const std::function<bool(const MethodSignatureTree&)>& check_sig) {
    const auto rid = owner & 0xffffffu;
    const auto start = tables.get(2, rid, 5);
    const auto end = rid == tables.count(2) ? tables.count(6) + 1 : tables.get(2, rid + 1, 5);
    const metadata::Method* found = nullptr;
    for (uint32_t row = start; row < end; ++row) {
        const auto& method = core.methods.at(row - 1);
        if (method.name != name) continue;
        if ((method.flags & flag_mask) != required_flags) continue;
        const auto sig = reader.read(method.token);
        if (!check_sig(sig)) continue;
        require(!found, "aggregate: ambiguous CoreLib method");
        found = &method;
    }
    require(found != nullptr, "aggregate: missing CoreLib method");
    return *found;
}

// Convert CoreLib MethodSignatureTree parameter/return types to typed Signature for stack trace formatting.
Signature diagnostic_signature(const MethodSignatureTree& sig, uint32_t ex_type, uint32_t agg_type,
                               uint32_t roc_type, uint32_t ienum_type, uint32_t func2_type) {
    Signature out{};
    out.instance = (sig.signature.calling_convention & 0x20u) != 0;
    const auto project = [&](const TypeNode& node) -> Type {
        switch (node.kind) {
        case ElementType::Void: return {};
        case ElementType::Boolean:
        case ElementType::Char:
        case ElementType::I4:
        case ElementType::U4:
        case ElementType::ValueType: return {Kind::I32};
        case ElementType::String: return {Kind::String};
        case ElementType::Object: return {Kind::Object};
        case ElementType::Class:
            if (node.type_token == ex_type || node.type_token == agg_type) return {Kind::Exception};
            return {Kind::Object};
        case ElementType::SzArray:
            if (is_szarray_of_class(node, ex_type)) return {Kind::ExceptionArray};
            return {Kind::Object};
        case ElementType::GenericInst:
            if (is_generic_class(node, roc_type, 1)) return {Kind::ExceptionList, 0};
            if (is_generic_class(node, ienum_type, 1)) return {Kind::ExceptionList, 1};
            if (is_generic_class(node, func2_type, 2)) return {Kind::Delegate};
            return {Kind::Object};
        default: return {Kind::Object};
        }
    };
    const auto& slots = sig.signature.children;
    if (!slots.empty()) out.result = project(slots[0]);
    for (size_t i = 1; i < slots.size(); ++i) {
        out.parameters.push_back(project(slots[i]));
    }
    return out;
}

uint32_t read_local_count(const metadata::Image& core, const Tables& tables, const metadata::Method& method) {
    if (!method.local_signature) return 0;
    const auto row = method.local_signature & 0xffffffu;
    require((method.local_signature >> 24) == 0x11u && row && row <= tables.count(17),
            "aggregate: invalid local signature token", 3);
    const auto range = tables.blob(tables.get(17, row, 0));
    metadata::ByteReader r(core.bytes, range);
    require(r.read8(range.offset) == 0x07u, "aggregate: invalid local signature header", 3);
    const uint8_t first = r.read8(range.offset + 1);
    require((first & 0x80u) == 0u && first <= 16u, "aggregate: unsupported CoreLib local count");
    return first;
}

struct CoreIds {
    uint32_t obj = 0, ex = 0, agg = 0, sys_ex = 0, arg_ex = 0, arg_null = 0, arg_oor = 0;
    uint32_t type = 0, rt_handle = 0, array = 0, sr = 0, throw_helper = 0;
    uint32_t ex_arg = 0, ex_res = 0, sz_helper = 0, roc = 0, list = 0;
    uint32_t ienum = 0, ilist = 0, icoll = 0, func2 = 0;
    uint32_t vsb = 0, span = 0, str = 0, math = 0, arr_pool = 0, unsafe = 0;

    uint32_t f_agg_inners = 0, f_agg_roc = 0;
    uint32_t f_ex_msg = 0, f_ex_inner = 0, f_ex_xcode = 0, f_ex_hresult = 0;
    uint32_t f_arg_param = 0;
    uint32_t f_roc_list = 0;
    uint32_t f_vsb_arr = 0, f_vsb_chars = 0, f_vsb_pos = 0;

    std::map<uint32_t, MethodId> method_by_token;
    std::map<uint32_t, FieldId> field_by_token;
    std::map<uint32_t, std::pair<ServiceId, const metadata::Method*>> service_by_token;

    const metadata::Method* m_func2_invoke = nullptr;
    const metadata::Method* m_list_ctor0 = nullptr;
    const metadata::Method* m_list_ctor_enum = nullptr;
    const metadata::Method* m_list_add = nullptr;
    const metadata::Method* m_list_to_array = nullptr;
    const metadata::Method* m_list_get_item = nullptr;
    const metadata::Method* m_list_get_count = nullptr;
    const metadata::Method* m_array_empty = nullptr;
    const metadata::Method* m_unsafe_as = nullptr;
    const metadata::Method* m_span_ctor_ptr = nullptr;
    const metadata::Method* m_span_op_implicit = nullptr;
    const metadata::Method* m_span_get_len = nullptr;
    const metadata::Method* m_span_get_item = nullptr;
    const metadata::Method* m_span_slice1 = nullptr;
    const metadata::Method* m_span_slice2 = nullptr;
    const metadata::Method* m_span_copy_to = nullptr;
    const metadata::Method* m_obj_to_string = nullptr;
    const metadata::Method* m_pool_shared = nullptr;
    const metadata::Method* m_pool_rent = nullptr;
    const metadata::Method* m_pool_return = nullptr;
};

// Resolve a CoreLib MemberRef (0x0A) or MethodSpec (0x2B) inside AggregateException / ReadOnlyCollection / VSB / SZArrayHelper.
Edge resolve_call_edge(const PeView& pe, const Tables& tables,
                       const MethodSignatureReader& reader, const CoreIds& ids,
                       const Instruction& ins, MethodId caller) {
    const uint32_t token = ins.operand;
    const uint32_t tag = token >> 24;
    const bool is_newobj = ins.op == 0x73;
    const bool is_virt = ins.op == 0x6f;

    // 1. Direct MethodDef (0x06) inside CoreLib
    if (tag == 0x06u) {
        if (ins.constraint) {
            // constrained. ValueStringBuilder callvirt Object.ToString() -> VsbToString
            // constrained. Span<char> callvirt Object.ToString() -> SpanToString service
            require(is_virt && token == ids.m_obj_to_string->token, "aggregate: unexpected constrained call");
            if (ins.constraint == ids.vsb) {
                return {EdgeKind::CallMethod, MethodId::VsbToString, ServiceId::None, FieldId::None,
                        TypeRole::None, nullptr, true};
            }
            require((ins.constraint >> 24) == 0x1bu, "aggregate: unexpected constrained TypeSpec");
            const auto spec = metadata::read_type_spec(pe, tables, ins.constraint);
            require(is_span_char(spec.type, ids.span), "aggregate: unexpected constrained Span type");
            return {EdgeKind::Service, MethodId::Count, ServiceId::SpanToString, FieldId::None,
                    TypeRole::None, ids.m_obj_to_string, true};
        }
        const auto m_it = ids.method_by_token.find(token);
        if (m_it != ids.method_by_token.end()) {
            return {is_newobj ? EdgeKind::NewObjMethod : EdgeKind::CallMethod,
                    m_it->second, ServiceId::None, FieldId::None, TypeRole::None, nullptr, is_virt};
        }
        const auto s_it = ids.service_by_token.find(token);
        if (s_it != ids.service_by_token.end()) {
            return {EdgeKind::Service, MethodId::Count, s_it->second.first, FieldId::None,
                    TypeRole::None, s_it->second.second, is_virt};
        }
        reject("aggregate: unsupported CoreLib MethodDef call");
    }

    // 2. MethodSpec (0x2B): Array.Empty<Exception>() or Unsafe.As<T[]>(object)
    if (tag == 0x2bu) {
        require(!is_newobj && !is_virt && !ins.constraint, "aggregate: unexpected MethodSpec call");
        const auto spec = metadata::read_method_spec(pe, tables, token, {1, 1});
        require((spec.method_token >> 24) == 0x06u && spec.arguments.size() == 1,
                "aggregate: unexpected MethodSpec target");
        if (spec.method_token == ids.m_array_empty->token) {
            require(is_local_class(spec.arguments[0], ids.ex), "aggregate: Array.Empty wrong type argument");
            return {EdgeKind::Service, MethodId::Count, ServiceId::ArrayEmptyException, FieldId::None,
                    TypeRole::None, ids.m_array_empty, false};
        }
        if (spec.method_token == ids.m_unsafe_as->token) {
            require(caller == MethodId::SzCount || caller == MethodId::SzItem,
                    "aggregate: Unsafe.As outside SZArrayHelper");
            require(spec.arguments[0].kind == ElementType::SzArray &&
                    spec.arguments[0].children.size() == 1 && is_mvar0(spec.arguments[0].children[0]),
                    "aggregate: Unsafe.As wrong generic argument");
            return {EdgeKind::Service, MethodId::Count, ServiceId::UnsafeAsArray, FieldId::None,
                    TypeRole::None, ids.m_unsafe_as, false};
        }
        reject("aggregate: unsupported CoreLib MethodSpec");
    }

    // 3. MemberRef (0x0A) on generic TypeSpec (List<Exception>, List<AggregateException>,
    //    ReadOnlyCollection<Exception>, ICollection<T>, IList<T>, Func<Exception,bool>,
    //    Span<char>, ArrayPool<char>)
    require(tag == 0x0au && !ins.constraint, "aggregate: unsupported CoreLib call token");
    const auto row = token & 0xffffffu;
    require(row && row <= tables.count(10), "aggregate: invalid MemberRef row", 3);
    const auto parent = tables.get(10, row, 0);
    require((parent & 7u) == 4u, "aggregate: MemberRef parent must be TypeSpec");
    const uint32_t spec_token = 0x1b000000u | (parent >> 3);
    const auto owner = metadata::read_type_spec(pe, tables, spec_token, {1, 1}).type;
    const auto name = tables.string(tables.get(10, row, 1));
    const auto sig = reader.read(token, {2, 1});
    const auto& slots = sig.signature.children;
    const bool inst = (sig.signature.calling_convention & 0x20u) != 0;

    // ReadOnlyCollection<Exception>
    if (is_generic_class(owner, ids.roc, 1) && is_local_class(owner.children[1], ids.ex)) {
        if (is_newobj && name == ".ctor" && inst && slots.size() == 2 && slots[0].kind == ElementType::Void &&
            is_generic_class(slots[1], ids.ilist, 1) && is_var0(slots[1].children[1])) {
            return {EdgeKind::NewObjMethod, MethodId::RocCtor, ServiceId::None, FieldId::None,
                    TypeRole::None, nullptr, false};
        }
        if (is_virt && name == "get_Count" && inst && slots.size() == 1 && slots[0].kind == ElementType::I4) {
            return {EdgeKind::CallMethod, MethodId::RocCount, ServiceId::None, FieldId::None,
                    TypeRole::None, nullptr, true};
        }
        if (is_virt && name == "get_Item" && inst && slots.size() == 2 && is_var0(slots[0]) &&
            slots[1].kind == ElementType::I4) {
            return {EdgeKind::CallMethod, MethodId::RocItem, ServiceId::None, FieldId::None,
                    TypeRole::None, nullptr, true};
        }
        reject("aggregate: unsupported ReadOnlyCollection<Exception> member");
    }

    // ICollection<!0>.get_Count() / IList<!0>.get_Item(int) inside ReadOnlyCollection<T>
    if (is_generic_class(owner, ids.icoll, 1) && is_var0(owner.children[1])) {
        require(caller == MethodId::RocCount && is_virt && name == "get_Count" && inst &&
                slots.size() == 1 && slots[0].kind == ElementType::I4,
                "aggregate: unexpected ICollection<T> call");
        return {EdgeKind::CallMethod, MethodId::SzCount, ServiceId::None, FieldId::None,
                TypeRole::None, nullptr, true};
    }
    if (is_generic_class(owner, ids.ilist, 1) && is_var0(owner.children[1])) {
        require(caller == MethodId::RocItem && is_virt && name == "get_Item" && inst &&
                slots.size() == 2 && is_var0(slots[0]) && slots[1].kind == ElementType::I4,
                "aggregate: unexpected IList<T> call");
        return {EdgeKind::CallMethod, MethodId::SzItem, ServiceId::None, FieldId::None,
                TypeRole::None, nullptr, true};
    }

    // Func<Exception, bool>.Invoke(Exception)
    if (is_generic_class(owner, ids.func2, 2) && is_local_class(owner.children[1], ids.ex) &&
        owner.children[2].kind == ElementType::Boolean) {
        require(is_virt && name == "Invoke" && inst && slots.size() == 2 &&
                slots[0].kind == ElementType::Var && slots[0].variable == 1 && is_var0(slots[1]),
                "aggregate: unexpected Func<Exception,bool> call");
        return {EdgeKind::Service, MethodId::Count, ServiceId::Func2Invoke, FieldId::None,
                TypeRole::None, ids.m_func2_invoke, true};
    }

    // List<Exception>
    if (is_generic_class(owner, ids.list, 1) && is_local_class(owner.children[1], ids.ex)) {
        if (is_newobj && name == ".ctor" && inst && slots.size() == 1 && slots[0].kind == ElementType::Void)
            return {EdgeKind::Service, MethodId::Count, ServiceId::ListExCtorEmpty, FieldId::None,
                    TypeRole::None, ids.m_list_ctor0, false};
        if (is_newobj && name == ".ctor" && inst && slots.size() == 2 && slots[0].kind == ElementType::Void &&
            is_generic_class(slots[1], ids.ienum, 1) && is_var0(slots[1].children[1]))
            return {EdgeKind::Service, MethodId::Count, ServiceId::ListExCtorEnum, FieldId::None,
                    TypeRole::None, ids.m_list_ctor_enum, false};
        if (!is_newobj && name == "Add" && inst && slots.size() == 2 && slots[0].kind == ElementType::Void &&
            is_var0(slots[1]))
            return {EdgeKind::Service, MethodId::Count, ServiceId::ListExAdd, FieldId::None,
                    TypeRole::None, ids.m_list_add, is_virt};
        if (!is_newobj && name == "ToArray" && inst && slots.size() == 1 &&
            slots[0].kind == ElementType::SzArray && slots[0].children.size() == 1 && is_var0(slots[0].children[0]))
            return {EdgeKind::Service, MethodId::Count, ServiceId::ListExToArray, FieldId::None,
                    TypeRole::None, ids.m_list_to_array, is_virt};
        reject("aggregate: unsupported List<Exception> member");
    }

    // List<AggregateException>
    if (is_generic_class(owner, ids.list, 1) && is_local_class(owner.children[1], ids.agg)) {
        if (is_newobj && name == ".ctor" && inst && slots.size() == 1 && slots[0].kind == ElementType::Void)
            return {EdgeKind::Service, MethodId::Count, ServiceId::ListAggCtorEmpty, FieldId::None,
                    TypeRole::None, ids.m_list_ctor0, false};
        if (!is_newobj && name == "Add" && inst && slots.size() == 2 && slots[0].kind == ElementType::Void &&
            is_var0(slots[1]))
            return {EdgeKind::Service, MethodId::Count, ServiceId::ListAggAdd, FieldId::None,
                    TypeRole::None, ids.m_list_add, is_virt};
        if (!is_newobj && name == "get_Item" && inst && slots.size() == 2 && is_var0(slots[0]) &&
            slots[1].kind == ElementType::I4)
            return {EdgeKind::Service, MethodId::Count, ServiceId::ListAggGetItem, FieldId::None,
                    TypeRole::None, ids.m_list_get_item, is_virt};
        if (!is_newobj && name == "get_Count" && inst && slots.size() == 1 && slots[0].kind == ElementType::I4)
            return {EdgeKind::Service, MethodId::Count, ServiceId::ListAggGetCount, FieldId::None,
                    TypeRole::None, ids.m_list_get_count, is_virt};
        reject("aggregate: unsupported List<AggregateException> member");
    }

    // Span<char>
    if (is_span_char(owner, ids.span)) {
        if (is_newobj && name == ".ctor" && inst && slots.size() == 3 && slots[0].kind == ElementType::Void &&
            slots[1].kind == ElementType::Pointer && slots[1].children.size() == 1 &&
            slots[1].children[0].kind == ElementType::Void && slots[2].kind == ElementType::I4)
            return {EdgeKind::Service, MethodId::Count, ServiceId::SpanCtorPtr, FieldId::None,
                    TypeRole::None, ids.m_span_ctor_ptr, false};
        if (!is_newobj && !inst && name == "op_Implicit" && slots.size() == 2 &&
            is_generic_value(slots[0], ids.span, 1) && is_var0(slots[0].children[1]) &&
            slots[1].kind == ElementType::SzArray && slots[1].children.size() == 1 && is_var0(slots[1].children[0]))
            return {EdgeKind::Service, MethodId::Count, ServiceId::SpanOpImplicit, FieldId::None,
                    TypeRole::None, ids.m_span_op_implicit, false};
        if (!is_newobj && inst && name == "get_Length" && slots.size() == 1 && slots[0].kind == ElementType::I4)
            return {EdgeKind::Service, MethodId::Count, ServiceId::SpanGetLength, FieldId::None,
                    TypeRole::None, ids.m_span_get_len, false};
        if (!is_newobj && inst && name == "get_Item" && slots.size() == 2 &&
            slots[0].kind == ElementType::ByRef && slots[0].children.size() == 1 && is_var0(slots[0].children[0]) &&
            slots[1].kind == ElementType::I4)
            return {EdgeKind::Service, MethodId::Count, ServiceId::SpanGetItem, FieldId::None,
                    TypeRole::None, ids.m_span_get_item, false};
        if (!is_newobj && inst && name == "Slice" && slots.size() == 2 &&
            is_generic_value(slots[0], ids.span, 1) && is_var0(slots[0].children[1]) &&
            slots[1].kind == ElementType::I4)
            return {EdgeKind::Service, MethodId::Count, ServiceId::SpanSlice1, FieldId::None,
                    TypeRole::None, ids.m_span_slice1, false};
        if (!is_newobj && inst && name == "Slice" && slots.size() == 3 &&
            is_generic_value(slots[0], ids.span, 1) && is_var0(slots[0].children[1]) &&
            slots[1].kind == ElementType::I4 && slots[2].kind == ElementType::I4)
            return {EdgeKind::Service, MethodId::Count, ServiceId::SpanSlice2, FieldId::None,
                    TypeRole::None, ids.m_span_slice2, false};
        if (!is_newobj && inst && name == "CopyTo" && slots.size() == 2 && slots[0].kind == ElementType::Void &&
            is_generic_value(slots[1], ids.span, 1) && is_var0(slots[1].children[1]))
            return {EdgeKind::Service, MethodId::Count, ServiceId::SpanCopyTo, FieldId::None,
                    TypeRole::None, ids.m_span_copy_to, false};
        reject("aggregate: unsupported Span<char> member");
    }

    // ArrayPool<char>
    if (is_generic_class(owner, ids.arr_pool, 1) && owner.children[1].kind == ElementType::Char) {
        if (!is_newobj && !inst && name == "get_Shared" && slots.size() == 1 &&
            is_generic_class(slots[0], ids.arr_pool, 1) && is_var0(slots[0].children[1]))
            return {EdgeKind::Service, MethodId::Count, ServiceId::ArrayPoolShared, FieldId::None,
                    TypeRole::None, ids.m_pool_shared, false};
        if (!is_newobj && inst && name == "Rent" && slots.size() == 2 &&
            slots[0].kind == ElementType::SzArray && slots[0].children.size() == 1 && is_var0(slots[0].children[0]) &&
            slots[1].kind == ElementType::I4)
            return {EdgeKind::Service, MethodId::Count, ServiceId::ArrayPoolRent, FieldId::None,
                    TypeRole::None, ids.m_pool_rent, is_virt};
        if (!is_newobj && inst && name == "Return" && slots.size() == 3 && slots[0].kind == ElementType::Void &&
            slots[1].kind == ElementType::SzArray && slots[1].children.size() == 1 && is_var0(slots[1].children[0]) &&
            slots[2].kind == ElementType::Boolean)
            return {EdgeKind::Service, MethodId::Count, ServiceId::ArrayPoolReturn, FieldId::None,
                    TypeRole::None, ids.m_pool_return, is_virt};
        reject("aggregate: unsupported ArrayPool<char> member");
    }

    reject("aggregate: unsupported CoreLib MemberRef call");
}

FieldId resolve_field_edge(const PeView& pe, const Tables& tables, const MethodSignatureReader& reader,
                           const CoreIds& ids, uint32_t token) {
    if ((token >> 24) == 0x04u) {
        const auto it = ids.field_by_token.find(token);
        require(it != ids.field_by_token.end(), "aggregate: unsupported CoreLib field");
        return it->second;
    }
    // ReadOnlyCollection<T>.list is accessed via MemberRef on ReadOnlyCollection<!0>.
    require((token >> 24) == 0x0au, "aggregate: invalid field token", 3);
    const auto row = token & 0xffffffu;
    require(row && row <= tables.count(10), "aggregate: invalid field MemberRef row", 3);
    const auto parent = tables.get(10, row, 0);
    require((parent & 7u) == 4u, "aggregate: unexpected field MemberRef parent");
    const auto owner = metadata::read_type_spec(pe, tables, 0x1b000000u | (parent >> 3), {1, 0}).type;
    const auto name = tables.string(tables.get(10, row, 1));
    require(is_generic_class(owner, ids.roc, 1) && is_var0(owner.children[1]) && name == "list",
            "aggregate: unexpected field MemberRef");
    const auto sig = reader.read_field(token, {1, 0}).type;
    require(is_generic_class(sig, ids.ilist, 1) && is_var0(sig.children[1]),
            "aggregate: unexpected ReadOnlyCollection.list field type");
    return FieldId::RocList;
}

TypeRole resolve_type_role(const PeView& pe, const Tables& tables, const CoreIds& ids, uint32_t token) {
    if (token == ids.ex) return TypeRole::Exception;
    if (token == ids.agg) return TypeRole::AggregateException;
    if (token == ids.vsb) return TypeRole::ValueStringBuilder;
    if ((token >> 24) == 0x1bu) {
        const auto spec = metadata::read_type_spec(pe, tables, token, {1, 1}).type;
        if (is_span_char(spec, ids.span)) return TypeRole::SpanChar;
        if (is_mvar0(spec)) return TypeRole::MethodGeneric0;
    }
    reject("aggregate: unsupported CoreLib type operand");
}

void verify_body(const metadata::Image& core, const PeView& pe, const Tables& tables,
                 const MethodSignatureReader& reader, const metadata::UserStringHeap& us,
                 const CoreIds& ids, MethodId id, AggregateProgram::Body& body) {
    const auto& method = *body.fn.method;
    require(!method.has_sections && (method.impl_flags & 0x27u) == 0 && method.il_size > 0,
            "aggregate: unsupported CoreLib method body");
    body.local_count = read_local_count(core, tables, method);
    decode(core, tables, body.fn);
    const auto& code = body.fn.code;
    require(!code.empty(), "aggregate: empty CoreLib method body", 3);
    const uint32_t arg_count = static_cast<uint32_t>(body.fn.signature.parameters.size()) +
                               (body.fn.signature.instance ? 1u : 0u);
    const auto last_op = code.back().op;
    require(last_op == 0x2au || last_op == 0x7au || last_op == 0x2bu || last_op == 0x38u,
            "aggregate: CoreLib method falls through", 3);

    for (const auto& ins : code) {
        require(!ins.tail && !ins.alignment && !ins.is_volatile && !ins.read_only,
                "aggregate: unsupported CoreLib prefix");
        if (ins.constraint) {
            require(ins.op == 0x6fu, "aggregate: constraint outside callvirt");
        }
        switch (ins.op) {
        case 0x00: // nop
        case 0x14: // ldnull
        case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
        case 0x1f: case 0x20: // ldc.i4*
        case 0x25: case 0x26: // dup, pop
        case 0x2a: // ret
        case 0x53: // stind.i2
        case 0x58: case 0x59: case 0x5a: // add, sub, mul
        case 0x69: case 0xe0: // conv.i4, conv.u
        case 0x7a: // throw
        case 0x8e: // ldlen
        case 0x9a: case 0xa2: // ldelem.ref, stelem.ref
        case 0xfe0f: // localloc
            break;
        case 0x02: case 0x03: case 0x04: case 0x05:
            require(ins.op - 0x02u < arg_count, "aggregate: invalid ldarg index", 3);
            break;
        case 0x0e: case 0x0f: // ldarg.s, ldarga.s
            require(ins.operand < arg_count, "aggregate: invalid ldarg.s index", 3);
            break;
        case 0x06: case 0x07: case 0x08: case 0x09:
            require(ins.op - 0x06u < body.local_count, "aggregate: invalid ldloc index", 3);
            break;
        case 0x0a: case 0x0b: case 0x0c: case 0x0d:
            require(ins.op - 0x0au < body.local_count, "aggregate: invalid stloc index", 3);
            break;
        case 0x11: case 0x12: case 0x13: // ldloc.s, ldloca.s, stloc.s
            require(ins.operand < body.local_count, "aggregate: invalid local.s index", 3);
            break;
        case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33:
        case 0x34: case 0x35: case 0x36: case 0x37:
        case 0x38: case 0x39: case 0x3a: case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f: case 0x40:
        case 0x41: case 0x42: case 0x43: case 0x44:
            require(ins.target < code.size(), "aggregate: branch target out of bounds", 3);
            break;
        case 0x72: // ldstr
            body.literals.emplace(ins.il, us.read(ins.operand, method.il_offset + ins.il + 1, 1024));
            break;
        case 0x28: case 0x6f: case 0x73:
            body.edges.emplace(ins.il, resolve_call_edge(pe, tables, reader, ids, ins, id));
            break;
        case 0x7b: case 0x7c: case 0x7d: {
            const auto fid = resolve_field_edge(pe, tables, reader, ids, ins.operand);
            body.edges.emplace(ins.il, Edge{EdgeKind::Field, MethodId::Count, ServiceId::None, fid});
            break;
        }
        case 0x75: // isinst
        case 0x8d: // newarr
        case 0xa3: // ldelem
        case 0xd0: // ldtoken
        case 0xfe15: { // initobj
            const auto role = resolve_type_role(pe, tables, ids, ins.operand);
            body.edges.emplace(ins.il, Edge{EdgeKind::TypeToken, MethodId::Count, ServiceId::None, FieldId::None, role});
            break;
        }
        default:
            reject("aggregate: unsupported CoreLib IL opcode");
        }
    }
}

}  // namespace aggregate_bind

const metadata::Image* resolve_aggregate_core(ManagedCalls* dependencies, const metadata::Image& caller,
                                              const metadata::Image*& facade, bool& framework_present) {
    facade = nullptr;
    framework_present = false;
    if (!dependencies) return nullptr;
    const auto core_display = linked_core_identity.substr(0, linked_core_identity.find(", Flags="));
    const auto runtime_display = aggregate_bind::runtime_identity.substr(
        0, aggregate_bind::runtime_identity.find(", Flags="));
    const metadata::Image* exact_core = dependencies->loaded_assembly(caller, "System.Private.CoreLib", core_display);
    const metadata::Image* exact_facade = dependencies->loaded_assembly(caller, "System.Runtime", runtime_display);
    const metadata::Image* any_core = exact_core ? exact_core :
        dependencies->loaded_assembly(caller, "System.Private.CoreLib", "");
    const metadata::Image* any_facade = exact_facade ? exact_facade :
        dependencies->loaded_assembly(caller, "System.Runtime", "");
    if (!any_core && !any_facade) return nullptr;
    framework_present = true;
    if (any_facade && !exact_facade)
        throw metadata::ParseError{5, 0, "aggregate: invalid System.Runtime assembly identity"};
    if (any_core && !exact_core)
        throw metadata::ParseError{5, 0, "aggregate: invalid System.Private.CoreLib assembly identity"};
    if (!exact_core)
        throw metadata::ParseError{5, 0, "aggregate: System.Private.CoreLib is required"};
    if (!exact_facade)
        throw metadata::ParseError{5, 0, "aggregate: System.Runtime facade is required"};
    facade = exact_facade;
    return exact_core;
}

bool is_aggregate_call(const Call& call, const std::map<uint32_t, std::string>& exceptions,
                       const std::map<uint32_t, uint32_t>& exception_bases) {
    if (call.builtin == Builtin::ExceptionExtra) {
        const auto op = static_cast<ExceptionOp>(call.id);
        if (op == ExceptionOp::InnerList || op == ExceptionOp::ListCount || op == ExceptionOp::ListItem ||
            op == ExceptionOp::Handle || op == ExceptionOp::Flatten) {
            return true;
        }
        if (op == ExceptionOp::Base || op == ExceptionOp::Message) {
            const auto base = exception_bases.find(call.owner.token);
            const auto key = base != exception_bases.end() ? base->second : call.owner.token;
            const auto it = exceptions.find(key);
            return it != exceptions.end() && it->second == "System.AggregateException";
        }
        return false;
    }
    if (call.builtin == Builtin::ExceptionCtor) {
        const auto op = static_cast<ExceptionOp>(call.id);
        if (op == ExceptionOp::Aggregate || op == ExceptionOp::AggregateMany) return true;
        if (!call.id && call.owner.kind == Kind::Exception) {
            const auto base = exception_bases.find(call.owner.token);
            const auto key = base != exception_bases.end() ? base->second : call.owner.token;
            const auto it = exceptions.find(key);
            return it != exceptions.end() && it->second == "System.AggregateException";
        }
    }
    return false;
}

std::shared_ptr<const AggregateProgram> bind_aggregate_program(const metadata::Image& core,
                                                               const metadata::Image* facade) {
    using namespace aggregate_bind;
    const PeView pe(core.bytes);
    const Tables tables(pe);
    require(metadata::token_identity(pe, tables) == linked_core_identity,
            "aggregate: wrong CoreLib identity");
    if (facade) {
        require(verify_facade_forwarder(*facade, "System", "AggregateException") &&
                verify_facade_forwarder(*facade, "System.Collections.ObjectModel", "ReadOnlyCollection`1"),
                "aggregate: missing System.Runtime forwarder to CoreLib");
    }
    const MethodSignatureReader reader(pe, tables);
    const metadata::UserStringHeap us(pe);

    CoreIds ids;
    ids.obj = find_type(tables, "System", "Object");
    ids.ex = find_type(tables, "System", "Exception");
    ids.agg = find_type(tables, "System", "AggregateException", 0x102001u, 0x102007u);
    {
        const auto base = tables.get(2, ids.agg & 0xffffffu, 3);
        require((base & 3u) == 0u && (0x02000000u | (base >> 2)) == ids.ex,
                "aggregate: AggregateException must inherit from System.Exception");
    }
    ids.sys_ex = find_type(tables, "System", "SystemException");
    ids.arg_ex = find_type(tables, "System", "ArgumentException");
    ids.arg_null = find_type(tables, "System", "ArgumentNullException");
    ids.arg_oor = find_type(tables, "System", "ArgumentOutOfRangeException");
    ids.type = find_type(tables, "System", "Type");
    ids.rt_handle = find_type(tables, "System", "RuntimeTypeHandle");
    ids.array = find_type(tables, "System", "Array");
    ids.sr = find_type(tables, "System", "SR");
    ids.throw_helper = find_type(tables, "System", "ThrowHelper");
    ids.ex_arg = find_type(tables, "System", "ExceptionArgument");
    ids.ex_res = find_type(tables, "System", "ExceptionResource");
    ids.sz_helper = find_type(tables, "System", "SZArrayHelper");
    ids.roc = find_type(tables, "System.Collections.ObjectModel", "ReadOnlyCollection`1", 0x102001u, 0x102007u);
    ids.list = find_type(tables, "System.Collections.Generic", "List`1");
    ids.ienum = find_type(tables, "System.Collections.Generic", "IEnumerable`1");
    ids.ilist = find_type(tables, "System.Collections.Generic", "IList`1");
    ids.icoll = find_type(tables, "System.Collections.Generic", "ICollection`1");
    ids.func2 = find_type(tables, "System", "Func`2");
    ids.vsb = find_type(tables, "System.Text", "ValueStringBuilder");
    ids.span = find_type(tables, "System", "Span`1");
    ids.str = find_type(tables, "System", "String");
    ids.math = find_type(tables, "System", "Math");
    ids.arr_pool = find_type(tables, "System.Buffers", "ArrayPool`1");
    ids.unsafe = find_type(tables, "System.Runtime.CompilerServices", "Unsafe");

    // Fields
    ids.f_agg_inners = find_field(tables, reader, ids.agg, "_innerExceptions", 0x21u,
        [&](const TypeNode& n) { return is_szarray_of_class(n, ids.ex); });
    ids.f_agg_roc = find_field(tables, reader, ids.agg, "_rocView", 0x01u,
        [&](const TypeNode& n) { return is_generic_class(n, ids.roc, 1) && is_local_class(n.children[1], ids.ex); });
    ids.f_ex_msg = find_field(tables, reader, ids.ex, "_message", 0x03u,
        [](const TypeNode& n) { return n.kind == ElementType::String; });
    ids.f_ex_inner = find_field(tables, reader, ids.ex, "_innerException", 0x21u,
        [&](const TypeNode& n) { return is_local_class(n, ids.ex); });
    ids.f_ex_xcode = find_field(tables, reader, ids.ex, "_xcode", 0x21u,
        [](const TypeNode& n) { return n.kind == ElementType::I4; });
    ids.f_ex_hresult = find_field(tables, reader, ids.ex, "_HResult", 0x01u,
        [](const TypeNode& n) { return n.kind == ElementType::I4; });
    ids.f_arg_param = find_field(tables, reader, ids.arg_ex, "_paramName", 0x21u,
        [](const TypeNode& n) { return n.kind == ElementType::String; });
    ids.f_roc_list = find_field(tables, reader, ids.roc, "list", 0x21u,
        [&](const TypeNode& n) { return is_generic_class(n, ids.ilist, 1) && is_var0(n.children[1]); });
    ids.f_vsb_arr = find_field(tables, reader, ids.vsb, "_arrayToReturnToPool", 0x01u, is_char_array);
    ids.f_vsb_chars = find_field(tables, reader, ids.vsb, "_chars", 0x01u,
        [&](const TypeNode& n) { return is_span_char(n, ids.span); });
    ids.f_vsb_pos = find_field(tables, reader, ids.vsb, "_pos", 0x01u,
        [](const TypeNode& n) { return n.kind == ElementType::I4; });

    ids.field_by_token = {
        {ids.f_agg_inners, FieldId::AggInnerExceptions},
        {ids.f_agg_roc, FieldId::AggRocView},
        {ids.f_ex_msg, FieldId::ExMessage},
        {ids.f_ex_inner, FieldId::ExInnerException},
        {ids.f_ex_xcode, FieldId::ExXcode},
        {ids.f_ex_hresult, FieldId::ExHResult},
        {ids.f_arg_param, FieldId::ArgParamName},
        {ids.f_roc_list, FieldId::RocList},
        {ids.f_vsb_arr, FieldId::VsbArray},
        {ids.f_vsb_chars, FieldId::VsbChars},
        {ids.f_vsb_pos, FieldId::VsbPos},
    };

    auto program = std::make_shared<AggregateProgram>();
    program->image = &core;
    program->aggregate_type = ids.agg;
    program->exception_type = ids.ex;
    read_enum_constants(pe, tables, ids.ex_arg, program->arg_names);
    read_enum_constants(pe, tables, ids.ex_res, program->resource_names);

    const auto reg = [&](MethodId id, uint32_t owner, std::string_view name, uint16_t flags, uint16_t mask,
                         const std::function<bool(const MethodSignatureTree&)>& pred) {
        const auto& m = find_method(core, tables, reader, owner, name, flags, mask, pred);
        auto& body = program->body(id);
        body.fn.method = &m;
        body.fn.origin = &core;
        body.fn.owner = owner;
        const auto tree = reader.read(m.token);
        body.fn.signature = diagnostic_signature(tree, ids.ex, ids.agg, ids.roc, ids.ienum, ids.func2);
        ids.method_by_token.emplace(m.token, id);
    };

    const auto inst0 = [](const MethodSignatureTree& s, ElementType ret) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 &&
               s.signature.children.size() == 1 && s.signature.children[0].kind == ret;
    };
    const auto stat0 = [](const MethodSignatureTree& s, ElementType ret) {
        return !s.generic_arity && s.signature.calling_convention == 0x00 &&
               s.signature.children.size() == 1 && s.signature.children[0].kind == ret;
    };

    // System.AggregateException (13 methods)
    reg(MethodId::Ctor0, ids.agg, ".ctor", 0x1886, 0x1897,
        [&](const auto& s) { return inst0(s, ElementType::Void); });
    reg(MethodId::CtorMsg, ids.agg, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::String;
    });
    reg(MethodId::CtorSingle, ids.agg, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 3 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::String &&
               is_local_class(s.signature.children[2], ids.ex);
    });
    reg(MethodId::CtorEnum, ids.agg, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void &&
               is_generic_class(s.signature.children[1], ids.ienum, 1) &&
               is_local_class(s.signature.children[1].children[1], ids.ex);
    });
    reg(MethodId::CtorArray, ids.agg, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && is_szarray_of_class(s.signature.children[1], ids.ex);
    });
    reg(MethodId::CtorMsgEnum, ids.agg, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 3 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::String &&
               is_generic_class(s.signature.children[2], ids.ienum, 1) &&
               is_local_class(s.signature.children[2].children[1], ids.ex);
    });
    reg(MethodId::CtorMsgArray, ids.agg, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 3 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::String &&
               is_szarray_of_class(s.signature.children[2], ids.ex);
    });
    reg(MethodId::CtorCore, ids.agg, ".ctor", 0x1881, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 4 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::String &&
               is_szarray_of_class(s.signature.children[2], ids.ex) && s.signature.children[3].kind == ElementType::Boolean;
    });
    reg(MethodId::GetBase, ids.agg, "GetBaseException", 0x0046, 0x0057, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 1 &&
               is_local_class(s.signature.children[0], ids.ex);
    });
    reg(MethodId::GetInnerExceptions, ids.agg, "get_InnerExceptions", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 1 &&
               is_generic_class(s.signature.children[0], ids.roc, 1) &&
               is_local_class(s.signature.children[0].children[1], ids.ex);
    });
    reg(MethodId::Handle, ids.agg, "Handle", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void &&
               is_generic_class(s.signature.children[1], ids.func2, 2) &&
               is_local_class(s.signature.children[1].children[1], ids.ex) &&
               s.signature.children[1].children[2].kind == ElementType::Boolean;
    });
    reg(MethodId::Flatten, ids.agg, "Flatten", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 1 &&
               is_local_class(s.signature.children[0], ids.agg);
    });
    reg(MethodId::AggGetMessage, ids.agg, "get_Message", 0x0046, 0x0057,
        [&](const auto& s) { return inst0(s, ElementType::String); });

    // ReadOnlyCollection<T> (3 methods)
    reg(MethodId::RocCtor, ids.roc, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void &&
               is_generic_class(s.signature.children[1], ids.ilist, 1) && is_var0(s.signature.children[1].children[1]);
    });
    reg(MethodId::RocCount, ids.roc, "get_Count", 0x0046, 0x0057,
        [&](const auto& s) { return inst0(s, ElementType::I4); });
    reg(MethodId::RocItem, ids.roc, "get_Item", 0x0046, 0x0057, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               is_var0(s.signature.children[0]) && s.signature.children[1].kind == ElementType::I4;
    });

    // SZArrayHelper (2 methods)
    reg(MethodId::SzCount, ids.sz_helper, "get_Count", 0x0003, 0x0017, [&](const auto& s) {
        return s.generic_arity == 1 && (s.signature.calling_convention & 0x20u) != 0 &&
               s.signature.children.size() == 1 && s.signature.children[0].kind == ElementType::I4;
    });
    reg(MethodId::SzItem, ids.sz_helper, "get_Item", 0x0003, 0x0017, [&](const auto& s) {
        return s.generic_arity == 1 && (s.signature.calling_convention & 0x20u) != 0 &&
               s.signature.children.size() == 2 && is_mvar0(s.signature.children[0]) &&
               s.signature.children[1].kind == ElementType::I4;
    });

    // Exception / ArgumentNullException / ArgumentException / SystemException / Object / SR / ThrowHelper
    reg(MethodId::ThrowIfNull, ids.arg_null, "ThrowIfNull", 0x0016, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x00 && s.signature.children.size() == 3 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::Object &&
               s.signature.children[2].kind == ElementType::String;
    });
    reg(MethodId::ThrowNullArg, ids.arg_null, "Throw", 0x0013, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x00 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::String;
    });
    reg(MethodId::ArgNullCtor, ids.arg_null, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::String;
    });
    reg(MethodId::ArgCtorMsg, ids.arg_ex, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::String;
    });
    reg(MethodId::ArgCtorMsgParam, ids.arg_ex, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 3 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::String &&
               s.signature.children[2].kind == ElementType::String;
    });
    reg(MethodId::SysExCtor, ids.sys_ex, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::String;
    });
    reg(MethodId::ExCtor0, ids.ex, ".ctor", 0x1886, 0x1897,
        [&](const auto& s) { return inst0(s, ElementType::Void); });
    reg(MethodId::ExCtorMsg, ids.ex, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::String;
    });
    reg(MethodId::ExCtorInner, ids.ex, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 3 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::String &&
               is_local_class(s.signature.children[2], ids.ex);
    });
    reg(MethodId::ExSetHResult, ids.ex, "set_HResult", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::I4;
    });
    reg(MethodId::ExGetMessage, ids.ex, "get_Message", 0x0046, 0x0057,
        [&](const auto& s) { return inst0(s, ElementType::String); });
    reg(MethodId::ExGetInner, ids.ex, "get_InnerException", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 1 &&
               is_local_class(s.signature.children[0], ids.ex);
    });
    reg(MethodId::ExGetType, ids.ex, "GetType", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 1 &&
               is_local_class(s.signature.children[0], ids.type);
    });
    reg(MethodId::ObjCtor, ids.obj, ".ctor", 0x1886, 0x1897,
        [&](const auto& s) { return inst0(s, ElementType::Void); });
    reg(MethodId::SrDefault, ids.sr, "get_AggregateException_ctor_DefaultMessage", 0x0013, 0x0017,
        [&](const auto& s) { return stat0(s, ElementType::String); });
    reg(MethodId::SrNullElem, ids.sr, "get_AggregateException_ctor_InnerExceptionNull", 0x0013, 0x0017,
        [&](const auto& s) { return stat0(s, ElementType::String); });
    reg(MethodId::SrArgNull, ids.sr, "get_ArgumentNull_Generic", 0x0013, 0x0017,
        [&](const auto& s) { return stat0(s, ElementType::String); });
    reg(MethodId::ThrowIndexLess, ids.throw_helper, "ThrowArgumentOutOfRange_IndexMustBeLessException", 0x0013, 0x0017,
        [&](const auto& s) { return stat0(s, ElementType::Void); });
    reg(MethodId::ThrowNullHelper, ids.throw_helper, "ThrowArgumentNullException", 0x0013, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x00 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && is_local_value(s.signature.children[1], ids.ex_arg);
    });

    // ValueStringBuilder (10 methods)
    reg(MethodId::VsbCtorSpan, ids.vsb, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && is_span_char(s.signature.children[1], ids.span);
    });
    reg(MethodId::VsbGetLength, ids.vsb, "get_Length", 0x0006, 0x0017,
        [&](const auto& s) { return inst0(s, ElementType::I4); });
    reg(MethodId::VsbSetLength, ids.vsb, "set_Length", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::I4;
    });
    reg(MethodId::VsbAppendChar, ids.vsb, "Append", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::Char;
    });
    reg(MethodId::VsbAppendString, ids.vsb, "Append", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::String;
    });
    reg(MethodId::VsbAppendSlow, ids.vsb, "AppendSlow", 0x0001, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::String;
    });
    reg(MethodId::VsbGrowAndAppend, ids.vsb, "GrowAndAppend", 0x0001, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::Char;
    });
    reg(MethodId::VsbGrow, ids.vsb, "Grow", 0x0001, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::I4;
    });
    reg(MethodId::VsbToString, ids.vsb, "ToString", 0x0046, 0x0057,
        [&](const auto& s) { return inst0(s, ElementType::String); });
    reg(MethodId::VsbDispose, ids.vsb, "Dispose", 0x0006, 0x0017,
        [&](const auto& s) { return inst0(s, ElementType::Void); });

    // Service MethodDefs inside CoreLib
    const auto reg_svc = [&](ServiceId sid, uint32_t owner, std::string_view name, uint16_t flags, uint16_t mask,
                             const std::function<bool(const MethodSignatureTree&)>& pred) -> const metadata::Method* {
        const auto& m = find_method(core, tables, reader, owner, name, flags, mask, pred);
        if (sid != ServiceId::None) ids.service_by_token.emplace(m.token, std::make_pair(sid, &m));
        return &m;
    };

    reg_svc(ServiceId::SrGetResourceString, ids.sr, "GetResourceString", 0x0013, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x00 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::String && s.signature.children[1].kind == ElementType::String;
    });
    reg_svc(ServiceId::SrExceptionWasThrown, ids.sr, "get_Exception_WasThrown", 0x0013, 0x0017,
        [&](const auto& s) { return stat0(s, ElementType::String); });
    reg_svc(ServiceId::SrFormat1, ids.sr, "Format", 0x0013, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x00 && s.signature.children.size() == 3 &&
               s.signature.children[0].kind == ElementType::String && s.signature.children[1].kind == ElementType::String &&
               s.signature.children[2].kind == ElementType::Object;
    });
    reg_svc(ServiceId::ExGetClassName, ids.ex, "GetClassName", 0x0001, 0x0017,
        [&](const auto& s) { return inst0(s, ElementType::String); });
    reg_svc(ServiceId::ObjectGetType, ids.obj, "GetType", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 1 &&
               is_local_class(s.signature.children[0], ids.type);
    });
    reg_svc(ServiceId::TypeGetTypeFromHandle, ids.type, "GetTypeFromHandle", 0x0016, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x00 && s.signature.children.size() == 2 &&
               is_local_class(s.signature.children[0], ids.type) && is_local_value(s.signature.children[1], ids.rt_handle);
    });
    reg_svc(ServiceId::TypeOpEquality, ids.type, "op_Equality", 0x0016, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x00 && s.signature.children.size() == 3 &&
               s.signature.children[0].kind == ElementType::Boolean &&
               is_local_class(s.signature.children[1], ids.type) && is_local_class(s.signature.children[2], ids.type);
    });
    reg_svc(ServiceId::ThrowGetOor, ids.throw_helper, "GetArgumentOutOfRangeException", 0x0011, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x00 && s.signature.children.size() == 3 &&
               is_local_class(s.signature.children[0], ids.arg_oor) &&
               is_local_value(s.signature.children[1], ids.ex_arg) && is_local_value(s.signature.children[2], ids.ex_res);
    });
    reg_svc(ServiceId::ThrowGetArgName, ids.throw_helper, "GetArgumentName", 0x0011, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x00 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::String && is_local_value(s.signature.children[1], ids.ex_arg);
    });
    reg_svc(ServiceId::StringGetLength, ids.str, "get_Length", 0x0006, 0x0017,
        [&](const auto& s) { return inst0(s, ElementType::I4); });
    reg_svc(ServiceId::StringGetChars, ids.str, "get_Chars", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Char && s.signature.children[1].kind == ElementType::I4;
    });
    reg_svc(ServiceId::StringCopyToSpan, ids.str, "CopyTo", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && is_span_char(s.signature.children[1], ids.span);
    });
    reg_svc(ServiceId::MathMinU32, ids.math, "Min", 0x0016, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x00 && s.signature.children.size() == 3 &&
               s.signature.children[0].kind == ElementType::U4 && s.signature.children[1].kind == ElementType::U4 &&
               s.signature.children[2].kind == ElementType::U4;
    });
    reg_svc(ServiceId::MathMaxU32, ids.math, "Max", 0x0016, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x00 && s.signature.children.size() == 3 &&
               s.signature.children[0].kind == ElementType::U4 && s.signature.children[1].kind == ElementType::U4 &&
               s.signature.children[2].kind == ElementType::U4;
    });

    ids.m_func2_invoke = reg_svc(ServiceId::None, ids.func2, "Invoke", 0x0046, 0x0057, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Var && s.signature.children[0].variable == 1 &&
               is_var0(s.signature.children[1]);
    });
    ids.m_list_ctor0 = reg_svc(ServiceId::None, ids.list, ".ctor", 0x1886, 0x1897,
        [&](const auto& s) { return inst0(s, ElementType::Void); });
    ids.m_list_ctor_enum = reg_svc(ServiceId::None, ids.list, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void &&
               is_generic_class(s.signature.children[1], ids.ienum, 1) && is_var0(s.signature.children[1].children[1]);
    });
    ids.m_list_add = reg_svc(ServiceId::None, ids.list, "Add", 0x0046, 0x0057, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void && is_var0(s.signature.children[1]);
    });
    ids.m_list_to_array = reg_svc(ServiceId::None, ids.list, "ToArray", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 1 &&
               s.signature.children[0].kind == ElementType::SzArray &&
               s.signature.children[0].children.size() == 1 && is_var0(s.signature.children[0].children[0]);
    });
    ids.m_list_get_item = reg_svc(ServiceId::None, ids.list, "get_Item", 0x0046, 0x0057, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               is_var0(s.signature.children[0]) && s.signature.children[1].kind == ElementType::I4;
    });
    ids.m_list_get_count = reg_svc(ServiceId::None, ids.list, "get_Count", 0x0046, 0x0057,
        [&](const auto& s) { return inst0(s, ElementType::I4); });
    ids.m_array_empty = reg_svc(ServiceId::None, ids.array, "Empty", 0x0016, 0x0017, [&](const auto& s) {
        return s.generic_arity == 1 && (s.signature.calling_convention & 0x20u) == 0 &&
               s.signature.children.size() == 1 && s.signature.children[0].kind == ElementType::SzArray &&
               s.signature.children[0].children.size() == 1 && is_mvar0(s.signature.children[0].children[0]);
    });
    ids.m_unsafe_as = reg_svc(ServiceId::None, ids.unsafe, "As", 0x0016, 0x0017, [&](const auto& s) {
        return s.generic_arity == 1 && (s.signature.calling_convention & 0x20u) == 0 &&
               s.signature.children.size() == 2 && is_mvar0(s.signature.children[0]) &&
               s.signature.children[1].kind == ElementType::Object;
    });
    ids.m_span_ctor_ptr = reg_svc(ServiceId::None, ids.span, ".ctor", 0x1886, 0x1897, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 3 &&
               s.signature.children[0].kind == ElementType::Void && s.signature.children[1].kind == ElementType::Pointer &&
               s.signature.children[1].children.size() == 1 && s.signature.children[1].children[0].kind == ElementType::Void &&
               s.signature.children[2].kind == ElementType::I4;
    });
    ids.m_span_op_implicit = reg_svc(ServiceId::None, ids.span, "op_Implicit", 0x0016, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x00 && s.signature.children.size() == 2 &&
               is_generic_value(s.signature.children[0], ids.span, 1) && is_var0(s.signature.children[0].children[1]) &&
               s.signature.children[1].kind == ElementType::SzArray &&
               s.signature.children[1].children.size() == 1 && is_var0(s.signature.children[1].children[0]);
    });
    ids.m_span_get_len = reg_svc(ServiceId::None, ids.span, "get_Length", 0x0006, 0x0017,
        [&](const auto& s) { return inst0(s, ElementType::I4); });
    ids.m_span_get_item = reg_svc(ServiceId::None, ids.span, "get_Item", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::ByRef && s.signature.children[0].children.size() == 1 &&
               is_var0(s.signature.children[0].children[0]) && s.signature.children[1].kind == ElementType::I4;
    });
    ids.m_span_slice1 = reg_svc(ServiceId::None, ids.span, "Slice", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               is_generic_value(s.signature.children[0], ids.span, 1) && is_var0(s.signature.children[0].children[1]) &&
               s.signature.children[1].kind == ElementType::I4;
    });
    ids.m_span_slice2 = reg_svc(ServiceId::None, ids.span, "Slice", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 3 &&
               is_generic_value(s.signature.children[0], ids.span, 1) && is_var0(s.signature.children[0].children[1]) &&
               s.signature.children[1].kind == ElementType::I4 && s.signature.children[2].kind == ElementType::I4;
    });
    ids.m_span_copy_to = reg_svc(ServiceId::None, ids.span, "CopyTo", 0x0006, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::Void &&
               is_generic_value(s.signature.children[1], ids.span, 1) && is_var0(s.signature.children[1].children[1]);
    });
    ids.m_obj_to_string = reg_svc(ServiceId::None, ids.obj, "ToString", 0x0046, 0x0057,
        [&](const auto& s) { return inst0(s, ElementType::String); });
    ids.m_pool_shared = reg_svc(ServiceId::None, ids.arr_pool, "get_Shared", 0x0016, 0x0017, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x00 && s.signature.children.size() == 1 &&
               is_generic_class(s.signature.children[0], ids.arr_pool, 1) && is_var0(s.signature.children[0].children[1]);
    });
    ids.m_pool_rent = reg_svc(ServiceId::None, ids.arr_pool, "Rent", 0x0046, 0x0057, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 2 &&
               s.signature.children[0].kind == ElementType::SzArray &&
               s.signature.children[0].children.size() == 1 && is_var0(s.signature.children[0].children[0]) &&
               s.signature.children[1].kind == ElementType::I4;
    });
    ids.m_pool_return = reg_svc(ServiceId::None, ids.arr_pool, "Return", 0x0046, 0x0057, [&](const auto& s) {
        return !s.generic_arity && s.signature.calling_convention == 0x20 && s.signature.children.size() == 3 &&
               s.signature.children[0].kind == ElementType::Void &&
               s.signature.children[1].kind == ElementType::SzArray &&
               s.signature.children[1].children.size() == 1 && is_var0(s.signature.children[1].children[0]) &&
               s.signature.children[2].kind == ElementType::Boolean;
    });

    // Decode & verify every single CoreLib method body in the closed graph.
    for (size_t i = 0; i < static_cast<size_t>(MethodId::Count); ++i) {
        const auto id = static_cast<MethodId>(i);
        verify_body(core, pe, tables, reader, us, ids, id, program->methods[i]);
    }

    // Verify critical structural anchors in SR / ThrowHelper so tampered resource streams fail preflight.
    for (const auto sr_id : {MethodId::SrDefault, MethodId::SrNullElem, MethodId::SrArgNull}) {
        const auto& b = program->body(sr_id);
        require(b.literals.size() == 1, "aggregate: invalid CoreLib SR getter");
        try {
            (void)linked_resource(core, b.literals.begin()->second);
        } catch (const StorageError& e) {
            throw ParseError{e.status, 0, e.reason};
        }
    }
    require(program->arg_names.count(20) && program->arg_names.count(21) && program->resource_names.count(1),
            "aggregate: missing CoreLib ThrowHelper enum metadata");

    return program;
}
