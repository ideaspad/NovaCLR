// Included by managed_calls.cpp after list_interface_bind.inc.
namespace {
uint32_t set_member_reference(const Module& core, uint32_t token, uint32_t owner) {
    using E = metadata::ElementType;
    const auto& t = core.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10))
        throw ParseError{4, 0, "invalid set member reference"};
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27))
        throw ParseError{4, 0, "invalid set member owner"};
    const auto path = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {1, 0});
    const auto& type = path.type;
    if (type.kind != E::GenericInst || type.children.size() != 2 || type.children[0].kind != E::Class ||
        type.children[0].type_token != owner || type.children[1].kind != E::Var || type.children[1].variable)
        throw ParseError{4, 0, "wrong set owner argument"};
    return row;
}

const Method& set_storage_method(const Module& core, uint32_t owner, uint32_t token, bool insert) {
    const auto& t = core.tables;
    const auto row = set_member_reference(core, token, owner);
    const auto name = insert ? "AddIfNotPresent" : "FindItemIndex";
    const auto exact = [&](metadata::FileRange blob) {
        typed::Shape shape(core.view(), blob);
        return insert ? shape.end({0x20,2,2,0x13,0,0x10,8}) : shape.end({0x20,1,8,0x13,0});
    };
    if (t.string(t.get(10, row, 1)) != name || !exact(t.blob(t.get(10, row, 2))))
        throw ParseError{4, 0, "wrong set helper reference"};
    const auto rid = owner & 0xffffffu;
    const Method* result = nullptr;
    for (auto i = core.first(rid); i < core.first(rid + 1); ++i) {
        const auto& m = core.image.methods.at(i - 1);
        if (m.name != name || !exact(t.blob(t.get(6, i, 4)))) continue;
        if (result || m.flags != 0x81 || m.impl_flags || !m.rva || m.token != (0x06000000u | i) ||
            core.view().owners.at(m.token) != owner)
            throw ParseError{4, 0, "invalid private set helper"};
        result = &m;
    }
    if (!result) throw ParseError{4, 0, "missing private set helper"};
    return *result;
}

void bind_set_body(typed::SetSlot& slot, const Module& core, uint32_t type) {
    using Operation = typed::SetSlot::Operation;
    const auto& t = core.tables;
    const auto& method = *slot.method;
    auto& fn = slot.body;
    const bool insert = slot.operation == Operation::Add;
    if (method.impl_flags || !method.rva || method.has_sections || method.max_stack > 8 ||
        !method.il_size || method.il_size > 64 || method.parameter_count != slot.signature.parameters.size())
        throw ParseError{5, 0, "unsupported set interface body"};
    if (insert) {
        const auto row = method.local_signature & 0xffffffu;
        if (method.local_count != 1 || method.local_signature >> 24 != 17 || !row || row > t.count(17) ||
            !typed::Shape(core.view(), t.blob(t.get(17, row, 0))).end({7,1,8}))
            throw ParseError{4, 0, "invalid set out local"};
        fn.locals.push_back({typed::Kind::I32});
    } else if (method.local_signature || method.local_count) {
        throw ParseError{5, 0, "unsupported set getter locals"};
    }
    fn.owner = 0x02000000u | type;
    fn.method = &method;
    fn.origin = &core.image;
    fn.signature = slot.signature;
    fn.declaring_arguments.push_back({typed::Kind::I32});
    typed::decode(core.view(), fn);
    const auto& code = fn.code;
    for (const auto& ins : code) {
        if (ins.is_volatile || ins.alignment || ins.constraint || ins.tail || ins.read_only)
            throw ParseError{5, 0, "unsupported set instruction prefix"};
    }
    // Verify a complete straight-line stack shape before any receiver can be
    // consumed or mutated. The local address is only an out argument to the
    // verified instance helper. No uninitialized local can be read or escape.
    const auto matches = [&](uint32_t peak, std::initializer_list<uint32_t> ops) {
        return method.max_stack >= peak && code.size() == ops.size() &&
            std::equal(ops.begin(), ops.end(), code.begin(),
                       [](uint32_t op, const typed::Instruction& ins) { return op == ins.op; });
    };
    if (insert) {
        const bool discard = slot.signature.result.kind == typed::Kind::Void;
        if (!(discard ? matches(3, {2,3,0x12,0x28,0x26,0x2a}) : matches(3, {2,3,0x12,0x28,0x2a})) ||
            code[2].operand != 0)
            throw ParseError{5, 0, "unsupported set insertion wrapper"};
        slot.helper = &set_storage_method(core, fn.owner, code[3].operand, true);
        return;
    }
    if (slot.operation == Operation::Contains) {
        if (!matches(2, {2,3,0x28,0x16,0xfe04,0x16,0xfe01,0x2a}))
            throw ParseError{5, 0, "unsupported set lookup wrapper"};
        slot.helper = &set_storage_method(core, fn.owner, code[2].operand, false);
        return;
    }
    if (slot.operation == Operation::IsReadOnly) {
        if (!matches(1, {0x16,0x2a}) && !matches(1, {0x17,0x2a}))
            throw ParseError{5, 0, "unsupported set property body"};
        return;
    }
    if (slot.operation != Operation::Count || !matches(2, {2,0x7b,2,0x7b,0x59,0x2a}))
        throw ParseError{5, 0, "unsupported set count instructions"};
    const auto check_field = [&](const typed::Instruction& ins, std::string_view field) {
        const auto row = set_member_reference(core, ins.operand, fn.owner);
        if (t.string(t.get(10, row, 1)) != field || !typed::Shape(core.view(), t.blob(t.get(10, row, 2))).end({6,8}))
            throw ParseError{4, 0, "wrong set field reference"};
        const auto end = type == t.count(2) ? t.count(4) + 1 : t.get(2, type + 1, 4);
        unsigned fields = 0;
        for (auto i = t.get(2, type, 4); i < end; ++i) {
            if (t.string(t.get(4, i, 1)) == field && t.get(4, i, 0) == 1 &&
                typed::Shape(core.view(), t.blob(t.get(4, i, 2))).end({6,8})) ++fields;
        }
        if (fields != 1) throw ParseError{4, 0, "ambiguous set field"};
        return ins.operand;
    };
    slot.used_field = check_field(code[1], "_count");
    slot.free_field = check_field(code[3], "_freeCount");
}
}  // namespace

int32_t typed::SetSlot::execute(IntLists& lists, uint32_t receiver, int32_t argument, const Service& service) const {
    enum class Role { Receiver, Integer, LocalAddress };
    struct Item { Role role; uint32_t bits; };
    Item stack[3]{};
    size_t size = 0;
    int32_t location = 0;
    const auto push = [&](Role role, uint32_t bits) {
        if (size == 3) throw StorageError{3, "invalid set evaluation depth"};
        stack[size++] = {role, bits};
    };
    const auto pop = [&](Role role) {
        if (!size || stack[size - 1].role != role) throw StorageError{3, "invalid set operand"};
        return stack[--size].bits;
    };
    const auto fields = lists.hash_fields(receiver);
    for (const auto& ins : body.code) {
        switch (ins.op) {
        case 2: push(Role::Receiver, receiver); break;
        case 3: push(Role::Integer, static_cast<uint32_t>(argument)); break;
        case 0x12: push(Role::LocalAddress, ins.operand); break;
        case 0x16: case 0x17: push(Role::Integer, ins.operand); break;
        case 0x26: pop(Role::Integer); break;
        case 0x28: {
            if (!helper) throw StorageError{3, "missing set storage target"};
            const bool add = operation == Operation::Add;
            if (add && pop(Role::LocalAddress) != 0) throw StorageError{3, "invalid set output slot"};
            const auto key = interp::signed_bits(pop(Role::Integer));
            const auto target = pop(Role::Receiver);
            if (service) service(ins, *helper);
            if (add) push(Role::Integer, lists.hash_insert(target, key, location));
            else push(Role::Integer, static_cast<uint32_t>(lists.hash_entry(target, key)));
            break;
        }
        case 0x7b:
            if (pop(Role::Receiver) != receiver || (ins.operand != used_field && ins.operand != free_field))
                throw StorageError{3, "invalid set count load"};
            push(Role::Integer, ins.operand == used_field ? fields.first : fields.second);
            break;
        case 0x59: case 0xfe04: case 0xfe01: {
            const auto right = pop(Role::Integer);
            const auto left = pop(Role::Integer);
            if (ins.op == 0x59) push(Role::Integer, left - right);
            else if (ins.op == 0xfe04) push(Role::Integer, interp::signed_bits(left) < interp::signed_bits(right));
            else push(Role::Integer, left == right);
            break;
        }
        case 0x2a:
            if (signature.result.kind == Kind::Void && !size) return 0;
            if (signature.result.kind == Kind::I32 && size == 1) return interp::signed_bits(pop(Role::Integer));
            throw StorageError{3, "invalid set interface return"};
        default: throw StorageError{3, "unexpected set instruction"};
        }
    }
    throw StorageError{3, "missing set interface return"};
}

const typed::SetSlot* ManagedCalls::set_slot(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->set_slots.find({&source, token});
    return found == index_->set_slots.end() ? nullptr : found->second.get();
}

const typed::SetSlot* ManagedCalls::bind_set_slot(const typed::Module& source, uint32_t token) {
    namespace views = typed::set_interface;
    const auto& t = source.tables;
    const auto rid = token & 0xffffffu;
    if (token >> 24 != 10 || !rid || rid > t.count(10)) return nullptr;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return nullptr;
    const auto name = t.string(t.get(10, rid, 1));
    const bool read_only = name == "get_IsReadOnly";
    if (!read_only && name != "get_Count" && name != "Add" && name != "Contains") return nullptr;
    typed::Shape owner(source, t.blob(t.get(27, parent >> 3, 0)));
    uint32_t reference = 0;
    if (!owner.take({0x15, 0x12}) || !owner.type_ref(reference) || !owner.end({1, 8})) return nullptr;
    const auto contract = views::contract(source, reference);
    if (!views::view(contract)) return nullptr;
    if (const auto* cached = set_slot(source.image, token)) return cached;
    const bool add = name == "Add";
    const bool count = name == "get_Count";
    const bool collection = contract == views::collection;
    if (read_only && !collection) return nullptr;
    if (!collection && (add ? contract != views::writable :
                        count ? contract != views::counted : contract != views::readable)) return nullptr;
    const auto shape = t.blob(t.get(10, rid, 2));
    const bool returns_void = collection && add;
    if (!(read_only ? typed::Shape(source, shape).end({0x20, 0, 2}) :
          count ? typed::Shape(source, shape).end({0x20, 0, 8}) :
          typed::Shape(source, shape).end({0x20, 1, static_cast<uint8_t>(returns_void ? 1 : 2), 0x13, 0})))
        return nullptr;
    for (const auto dependency : {"System.Runtime", "System.Private.CoreLib"}) {
        if (std::none_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == dependency;
        })) return nullptr;
    }
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);
    const auto request = metadata::read_linked_generic_ref(from.pe, from.tables, token);
    if (metadata::read_assembly_ref(from.pe, from.tables, request.assembly_ref) != runtime_identity)
        throw ParseError{4, 0, "wrong set facade"};
    const auto iface = index_->catalog.resolve(runtime_identity, request.type);
    const auto set = index_->catalog.resolve(core_identity, "System.Collections.Generic.HashSet`1");
    if (set.module != iface.module) throw ParseError{4, 0, "wrong set implementation module"};
    const auto& core = *index_->modules.at(set.module);
    const auto body = list_interface_slot(source, token, core, iface.type_rid, set.type_rid, collection);
    if (collection || contract == views::counted) {
        const auto derived = index_->catalog.resolve(core_identity,
            collection ? "System.Collections.Generic.ISet`1" : "System.Collections.Generic.IReadOnlySet`1");
        if (derived.module != set.module) throw ParseError{4, 0, "invalid set interface inheritance"};
        collection_contract_spec(core, derived.type_rid, set.type_rid);
        collection_contract_spec(core, iface.type_rid, derived.type_rid);
    }
    auto slot = std::make_unique<typed::SetSlot>();
    slot->method = &core.image.methods.at((body & 0xffffffu) - 1);
    slot->image = &core.image;
    slot->contract = contract;
    using Operation = typed::SetSlot::Operation;
    slot->operation = count ? Operation::Count : read_only ? Operation::IsReadOnly :
                      add ? Operation::Add : Operation::Contains;
    slot->signature.instance = true;
    if (!returns_void) slot->signature.result = {typed::Kind::I32};
    if (!count && !read_only) slot->signature.parameters.push_back({typed::Kind::I32});
    bind_set_body(*slot, core, set.type_rid);
    return index_->set_slots.emplace(std::make_pair(&source.image, token), std::move(slot)).first->second.get();
}
