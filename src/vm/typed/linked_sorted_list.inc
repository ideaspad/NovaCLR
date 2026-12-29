// Included at the end of linked_list_item.cpp inside namespace novaclr::vm::typed.
// Executes original .NET 10.0.14 System.Collections.dll + System.Private.CoreLib.dll
// IL for System.Collections.Generic.SortedList<TKey, TValue> (<int, int>,
// <int, string>, <string, int>) and its nested KeyList / ValueList views.

uint32_t RefSortedLists::allocate(bool string_keys) {
    if (entries_.size() >= 65536) throw StorageError{7, "sorted list count limit"};
    entries_.emplace_back();
    entries_.back().string_keys = string_keys;
    return static_cast<uint32_t>(entries_.size());
}

RefSortedLists::Entry& RefSortedLists::entry(uint32_t id) {
    if (!id || id > entries_.size()) throw StorageError{3, "invalid ref sorted list handle"};
    return entries_[id - 1];
}

const RefSortedLists::Entry& RefSortedLists::entry(uint32_t id) const {
    if (!id || id > entries_.size()) throw StorageError{3, "invalid ref sorted list handle"};
    return entries_[id - 1];
}

uint32_t RefSortedLists::get_cached_view(SortedListVariant variant, uint32_t owner_id, bool is_values) const {
    if (variant == SortedListVariant::IntInt) {
        const auto it = int_int_views_.find(owner_id);
        if (it == int_int_views_.end()) return 0;
        return is_values ? it->second.second : it->second.first;
    }
    const auto& e = entry(owner_id);
    return is_values ? e.value_view : e.key_view;
}

uint32_t RefSortedLists::create_view(SortedListVariant variant, uint32_t owner_id, bool is_values) {
    if (views_.size() >= 65536) throw StorageError{7, "sorted list view count limit"};
    views_.push_back({variant, is_values, owner_id});
    return static_cast<uint32_t>(views_.size());
}

void RefSortedLists::set_cached_view(SortedListVariant variant, uint32_t owner_id, bool is_values, uint32_t view_id) {
    if (variant == SortedListVariant::IntInt) {
        auto& pair = int_int_views_[owner_id];
        if (is_values) pair.second = view_id;
        else pair.first = view_id;
        return;
    }
    auto& e = entry(owner_id);
    if (is_values) e.value_view = view_id;
    else e.key_view = view_id;
}

uint32_t RefSortedLists::get_or_create_view(SortedListVariant variant, uint32_t owner_id, bool is_values) {
    if (const auto existing = get_cached_view(variant, owner_id, is_values)) return existing;
    const auto created = create_view(variant, owner_id, is_values);
    set_cached_view(variant, owner_id, is_values, created);
    return created;
}

const RefSortedLists::View& RefSortedLists::view(uint32_t view_id) const {
    if (!view_id || view_id > views_.size()) throw StorageError{3, "invalid sorted list view handle"};
    return views_[view_id - 1];
}

void RefSortedLists::account_capacity(uint32_t old_cap, uint32_t new_cap) {
    if (new_cap > item_limit || (new_cap > old_cap && new_cap - old_cap > item_limit - allocated_))
        throw StorageError{7, "sorted list capacity limit"};
    allocated_ = allocated_ - old_cap + new_cap;
}

void RefSortedLists::append_roots(uint32_t id, std::vector<gc::Ref>& roots) const {
    if (!id || id > entries_.size()) return;
    if (const auto refs = entries_[id - 1].refs) roots.push_back(refs);
}

void RefSortedLists::append_view_roots(uint32_t view_id, std::vector<gc::Ref>& roots) const {
    if (!view_id || view_id > views_.size()) return;
    const auto& v = views_[view_id - 1];
    if (v.variant != SortedListVariant::IntInt) append_roots(v.owner_id, roots);
}

namespace sorted_list_detail {

constexpr std::string_view collections_identity =
    "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view runtime_identity_sv =
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr uint32_t sl_stack_limit = 8;
constexpr uint32_t sl_max_locals = 8;

enum BodyId : uint8_t {
    // System.Collections.dll — SortedList<TKey, TValue>
    SlCtor0, SlCtorCap, SlCtorComp, SlCtorCapComp,
    SlAdd, SlGetCap, SlSetCap, SlGetComp, SlGetCount,
    SlGetKeys, SlGetValues, SlGetKeyListHelper, SlGetValueListHelper,
    SlClear, SlContainsKey, SlContainsValue, SlEnsureCap,
    SlGetValAt, SlSetValAt, SlGetKeyAt,
    SlGetItem, SlSetItem, SlIndexOfKey, SlIndexOfValue,
    SlInsert, SlTryGetValue, SlRemoveAt, SlRemove, SlTrimExcess,
    // System.Collections.dll — KeyList
    KlCtor, KlGetCount, KlIsReadOnly, KlAdd, KlClear, KlContains,
    KlCopyTo, KlInsert, KlGetItem, KlSetItem, KlIndexOf, KlRemove, KlRemoveAt,
    // System.Collections.dll — ValueList
    VlCtor, VlGetCount, VlIsReadOnly, VlAdd, VlClear, VlContains,
    VlCopyTo, VlInsert, VlGetItem, VlSetItem, VlIndexOf, VlRemove, VlRemoveAt,
    // System.Collections.dll — System.SR
    ColSrUsingKeys, ColSrGetRes, ColSrFormat2, ColSrGetRM,
    ColSrSmallCap, ColSrDupKey, ColSrIdxLess, ColSrNestedWrite, ColSrKeySet, ColSrKeyNotFound,
    // System.Private.CoreLib.dll
    CoreObjCtor, CoreArrEmptyKey, CoreArrEmptyVal, CoreArrMaxLen, CoreCompDefault,
    CoreArrBinSearch, CoreSortHelperDef, CoreGenSortBin5, CoreGenSortBin4,
    CoreInt32CompareTo, CoreStringCompareTo,
    CoreArrIndexOfStr, CoreEqCompDefault, CoreEqCompIndexOf, CoreStrEqEquals, CoreStringEquals2,
    CoreThrowIfNeg, CoreInt32IsNeg, CoreThrowNeg,
    CoreThrowIfNull, CoreThrowNull,
    CoreInt32ToStr, CoreStrToStr,
    CoreSrUsingKeys, CoreSrFormat3, CoreSrMustBeNonNeg,
    BodyCount
};

enum class EdgeKind : uint8_t {
    None,
    CallBody,
    // Field accesses
    FieldKeys, FieldValues, FieldSize, FieldVersion, FieldComparer, FieldKeyList, FieldValueList,
    FieldKeyListDict, FieldValueListDict,
    FieldSrUsingKeys, FieldSrResourceManager,
    FieldCoreEmptyArray, FieldCoreSortHelper, FieldCoreComparerDefault, FieldCoreEqCompDefault,
    FieldCoreSrUsingKeys,
    // Array transfers & searches delegated to CoreLib sub-plans
    SvcArrCopy3Key, SvcArrCopy3Val,
    SvcArrCopy5Key, SvcArrCopy5Val,
    SvcArrCopy5KeyToDest, SvcArrCopy5ValToDest,
    SvcArrClearKey, SvcArrClearVal,
    SvcArrIndexOfInt,
    // RuntimeHelpers / String / Resource / Exception services
    SvcIsRefKey, SvcIsRefVal, SvcIsBitwiseEqStr,
    SvcTypeFromHandle, SvcRmCtor, SvcRmGetString, SvcColStringFormat2,
    SvcCoreSrGetRes, SvcCoreStringFormat3,
    SvcStringCompare, SvcStringLength, SvcStringEqualsHelper, SvcInt32ToDecStr,
    SvcCtorArgEx2, SvcCtorArgOutOfRange3, SvcCtorArgNull1, SvcCtorKeyNotFound1, SvcCtorNotSupported1,
    // Object construction for KeyList / ValueList
    NewKeyList, NewValueList,
};

struct Edge {
    EdgeKind kind = EdgeKind::None;
    BodyId callee = BodyCount;
    const Image* target_image = nullptr;
    const Method* target_method = nullptr;
    uint32_t token = 0;
};

struct BoundBody {
    Function fn;
    std::vector<Edge> edges;
    std::map<size_t, std::u16string> literals;
    bool in_core = false;
    bool bound = false;
};

enum class ValTag : uint8_t {
    Empty,
    I32,
    I64,
    F64,
    String,
    Receiver,      // SortedList instance
    ViewReceiver,  // KeyList or ValueList instance
    KeyArr,        // current this.keys (bits=0) or local newKeys (bits=1)
    ValArr,        // current this.values (bits=0) or local newValues (bits=1)
    DestArr,       // caller's CopyTo destination array (int[] or string[])
    Comparer,      // default comparer sentinel (bits=1) or null (bits=0)
    SortHelper,    // ArraySortHelper<T>.Default sentinel
    EqComparer,    // EqualityComparer<string>.Default sentinel
    OutRef,        // TryGetValue out TValue ref
    LocalAddr,     // ldloca local index
    ArgKeyAddr,    // ldarga key (for constrained ToString)
    ElemKeyAddr,   // ldelema keys[mid] (for constrained CompareTo)
    TypeHandle,    // RuntimeTypeHandle / Type (FxResources.System.Collections.SR)
    ResMgr,        // ResourceManager
    BoxedI32,      // boxed Int32 (actual value for SR.Format / ArgumentOutOfRangeException)
    BoxedStr,      // boxed String (key for ThrowIfNull / SR.Format)
    ExceptionObj,  // constructed exception pending throw
};

struct SlotVal {
    ValTag tag = ValTag::Empty;
    uint64_t bits = 0;
    std::u16string text;  // carries resource keys / formatted strings cleanly
};

bool has_no_module_init(const Module& mod) {
    const auto it = mod.classes.find(0x02000001u);
    return it == mod.classes.end() || !it->second.initializer;
}

bool is_collections_module(const Module& mod) {
    return has_no_module_init(mod) &&
           metadata::token_identity(mod.pe, mod.tables) == collections_identity;
}

std::u16string int32_to_u16(int32_t value) {
    const auto s = std::to_string(value);
    return std::u16string(s.begin(), s.end());
}

uint32_t find_type(const Module& mod, std::string_view space, std::string_view name, uint32_t enclosing = 0) {
    const auto& t = mod.tables;
    uint32_t found = 0;
    for (uint32_t row = 1; row <= t.count(2); ++row) {
        const auto token = 0x02000000u | row;
        const auto it = mod.classes.find(token);
        if (it == mod.classes.end()) continue;
        if (it->second.enclosing != enclosing) continue;
        if (t.string(t.get(2, row, 1)) != name || t.string(t.get(2, row, 2)) != space) continue;
        require(!found, "ambiguous SortedList type definition");
        found = token;
    }
    require(found, "missing SortedList type definition");
    return found;
}

const Method& find_method_sig(const Module& mod, uint32_t owner, std::string_view name,
                              std::initializer_list<uint8_t> sig_bytes, uint16_t expected_flags = 0,
                              const char* label = "missing SortedList method") {
    const auto& t = mod.tables;
    const auto row = owner & mask;
    const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
    const Method* found = nullptr;
    for (auto i = t.get(2, row, 5); i < end; ++i) {
        if (t.string(t.get(6, i, 3)) != name) continue;
        const auto blob = t.blob(t.get(6, i, 4));
        if (blob.size != sig_bytes.size() ||
            !std::equal(sig_bytes.begin(), sig_bytes.end(), mod.image.bytes.data() + blob.offset))
            continue;
        const auto& m = definition(mod, 0x06000000u | i);
        if (expected_flags && m.flags != expected_flags) continue;
        require(!found && mod.owners.at(m.token) == owner, "ambiguous SortedList method");
        found = &m;
    }
    require(found, label);
    return *found;
}

const Method& find_method_arity(const Module& mod, uint32_t owner, std::string_view name,
                                uint32_t param_count, uint32_t generic_arity, bool instance) {
    const auto& t = mod.tables;
    const auto row = owner & mask;
    const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
    metadata::MethodSignatureReader reader(mod.pe, t);
    const Method* found = nullptr;
    for (auto i = t.get(2, row, 5); i < end; ++i) {
        if (t.string(t.get(6, i, 3)) != name) continue;
        const auto& m = definition(mod, 0x06000000u | i);
        if (m.parameter_count != param_count) continue;
        const auto sig = reader.read(m.token);
        if (sig.generic_arity != generic_arity) continue;
        if (((sig.signature.calling_convention & 0x20u) != 0) != instance) continue;
        require(!found && mod.owners.at(m.token) == owner, "ambiguous helper method");
        found = &m;
    }
    require(found, "missing helper method");
    return *found;
}

bool match_member_ref_owner(const Module& mod, uint32_t mref_token, uint32_t expected_type_def) {
    const auto& t = mod.tables;
    const auto rid = mref_token & mask;
    if ((mref_token >> 24) != 10 || !rid || rid > t.count(10)) return false;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) != 4) return false;
    const auto spec = metadata::read_type_spec(mod.pe, t, 0x1b000000u | (parent >> 3), {2, 0}).type;
    if (spec.kind != E::GenericInst || spec.children.size() != 3) return false;
    return spec.children[0].kind == E::Class && spec.children[0].type_token == expected_type_def &&
           spec.children[1].kind == E::Var && spec.children[1].variable == 0 &&
           spec.children[2].kind == E::Var && spec.children[2].variable == 1;
}

// Verify a MemberRef parent in System.Collections.dll pointing to a System.Runtime / CoreLib TypeRef.
bool match_ref_parent(const Module& mod, uint32_t mref_token, std::string_view space, std::string_view name) {
    const auto& t = mod.tables;
    const auto rid = mref_token & mask;
    if ((mref_token >> 24) != 10 || !rid || rid > t.count(10)) return false;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) == 1) {
        const auto tr = parent >> 3;
        return tr && tr <= t.count(1) && t.string(t.get(1, tr, 1)) == name && t.string(t.get(1, tr, 2)) == space;
    }
    if ((parent & 7u) == 4) {
        const auto spec = metadata::read_type_spec(mod.pe, t, 0x1b000000u | (parent >> 3), {2, 2}).type;
        if (spec.kind != E::GenericInst || spec.children.empty()) return false;
        const auto& head = spec.children[0];
        if (head.kind != E::Class && head.kind != E::ValueType) return false;
        if ((head.type_token >> 24) == 1) {
            const auto tr = head.type_token & mask;
            return tr && tr <= t.count(1) && t.string(t.get(1, tr, 1)) == name && t.string(t.get(1, tr, 2)) == space;
        }
        if ((head.type_token >> 24) == 2) {
            const auto td = head.type_token & mask;
            return td && td <= t.count(2) && t.string(t.get(2, td, 1)) == name && t.string(t.get(2, td, 2)) == space;
        }
    }
    return false;
}

bool match_blob(const Module& mod, metadata::FileRange blob, std::initializer_list<uint8_t> bytes) {
    return blob.size == bytes.size() &&
           std::equal(bytes.begin(), bytes.end(), mod.image.bytes.data() + blob.offset);
}

// Single-variant compiled plan holding verified System.Collections.dll + CoreLib bodies,
// ArrayMove sub-plans, and Array.IndexOf<int> sub-plan.
struct VariantPlan {
    SortedListVariant variant = SortedListVariant::IntInt;
    const Image* col_image = nullptr;
    const Image* core_image = nullptr;
    uint32_t sl_type = 0;
    uint32_t kl_type = 0;
    uint32_t vl_type = 0;
    uint32_t sr_type = 0;
    uint32_t fx_sr_type = 0;

    std::array<BoundBody, BodyCount> bodies{};
    std::map<std::u16string, std::u16string> col_resources;
    std::map<std::u16string, std::u16string> core_resources;

    std::shared_ptr<LinkedListItem::ArrayMove> copy3_key;
    std::shared_ptr<LinkedListItem::ArrayMove> copy3_val;
    std::shared_ptr<LinkedListItem::ArrayMove> copy5_key;
    std::shared_ptr<LinkedListItem::ArrayMove> copy5_val;
    std::shared_ptr<LinkedListItem::ArrayMove> clear_key;
    std::shared_ptr<LinkedListItem::ArrayMove> clear_val;
    std::shared_ptr<LinkedListItem> index_of_int;

    const Method* m_copy3 = nullptr;
    const Method* m_copy5 = nullptr;
    const Method* m_clear3 = nullptr;
    const Method* m_index_of_4 = nullptr;
    const Method* m_is_ref = nullptr;
    const Method* m_is_bitwise = nullptr;
    const Method* m_type_from_handle = nullptr;
    const Method* m_rm_ctor = nullptr;
    const Method* m_rm_get_string = nullptr;
    const Method* m_str_format2 = nullptr;
    const Method* m_str_format3 = nullptr;
    const Method* m_core_sr_get_res = nullptr;
    const Method* m_str_compare3 = nullptr;
    const Method* m_str_length = nullptr;
    const Method* m_str_equals_helper = nullptr;
    const Method* m_int32_to_dec = nullptr;
    const Method* m_arg_ex2 = nullptr;
    const Method* m_arg_oor3 = nullptr;
    const Method* m_arg_null1 = nullptr;
    const Method* m_knf1 = nullptr;
    const Method* m_notsup1 = nullptr;

    bool key_is_str() const noexcept { return variant == SortedListVariant::StringInt; }
    bool val_is_str() const noexcept { return variant == SortedListVariant::IntString; }
    uint8_t key_tag() const noexcept { return key_is_str() ? 14u : 8u; }
    uint8_t val_tag() const noexcept { return val_is_str() ? 14u : 8u; }

    size_t bytes() const noexcept {
        size_t total = 0;
        for (const auto& b : bodies) {
            if (b.bound && b.fn.method) total += b.fn.method->il_size;
        }
        if (copy3_key) total += copy3_key->bytes();
        if (copy3_val && copy3_val != copy3_key) total += copy3_val->bytes();
        if (copy5_key) total += copy5_key->bytes();
        if (copy5_val && copy5_val != copy5_key) total += copy5_val->bytes();
        if (clear_key) total += clear_key->bytes();
        if (clear_val && clear_val != clear_key) total += clear_val->bytes();
        if (index_of_int) total += index_of_int->bytes();
        return total;
    }

    struct Binder {
        VariantPlan& plan;
        const Module& col;
        const Module& core;
        uint32_t core_obj = 0, core_arr = 0, core_comp = 0, core_eq = 0, core_str_eq = 0;
        uint32_t core_sort_helper = 0, core_gen_sort = 0, core_i32 = 0, core_str = 0;
        uint32_t core_arg_ex = 0, core_arg_oor = 0, core_arg_null = 0, core_knf = 0, core_notsup = 0;
        uint32_t core_sr = 0, core_rh = 0, core_type = 0, core_rm = 0, core_num = 0;

        Binder(VariantPlan& p, const Module& c, const Module& k) : plan(p), col(c), core(k) {
            require(is_collections_module(col), "invalid System.Collections assembly");
            require(linked_core_module(core) && has_no_module_init(core), "invalid CoreLib assembly");
            plan.col_image = &col.image;
            plan.core_image = &core.image;

            // Verify SortedList`2, KeyList, ValueList, System.SR, FxResources.System.Collections.SR in System.Collections.
            plan.sl_type = find_type(col, "System.Collections.Generic", "SortedList`2");
            const auto& sl_cls = col.classes.at(plan.sl_type);
            const auto sl_row = plan.sl_type & mask;
            metadata::MethodSignatureReader col_reader(col.pe, col.tables);
            require(!sl_cls.enclosing && !sl_cls.is_interface && sl_cls.generic &&
                    sl_cls.attributes == 0x102001u && col_reader.type_arity(plan.sl_type) == 2 &&
                    !sl_cls.initializer, "invalid SortedList`2 type definition");
            const auto& ct = col.tables;
            {
                const uint32_t owner_coded = sl_row << 1; // TypeOrMethodDef tag 0 = TypeDef
                uint32_t gp_count = 0;
                uint32_t gp_rids[2] = {0, 0};
                for (uint32_t g = 1; g <= ct.count(42); ++g) {
                    if (ct.get(42, g, 2) != owner_coded) continue;
                    require(gp_count < 2 && ct.get(42, g, 0) == gp_count && ct.get(42, g, 1) == 0,
                            "unexpected SortedList`2 generic parameter");
                    gp_rids[gp_count++] = g;
                }
                require(gp_count == 2, "missing SortedList`2 generic parameters");
                for (uint32_t gc = 1; gc <= ct.count(44); ++gc) {
                    const auto gp = ct.get(44, gc, 0);
                    require(gp != gp_rids[0] && gp != gp_rids[1], "unexpected SortedList`2 generic constraint");
                }
            }

            // Verify all 7 instance fields of SortedList`2 in exact layout order.
            const auto f_end = sl_row == ct.count(2) ? ct.count(4) + 1 : ct.get(2, sl_row + 1, 4);
            constexpr std::array<std::string_view, 7> expected_fields{
                "keys", "values", "_size", "version", "comparer", "keyList", "valueList"};
            size_t fi = 0;
            for (auto i = ct.get(2, sl_row, 4); i < f_end; ++i) {
                const auto attr = ct.get(4, i, 0);
                if (attr & 0x10u) continue;
                require(fi < expected_fields.size() && ct.string(ct.get(4, i, 1)) == expected_fields[fi] &&
                        col.owners.at(0x04000000u | i) == plan.sl_type, "SortedList`2 field layout mismatch");
                const auto f = col_reader.read_field(0x04000000u | i);
                if (fi == 0) require(f.type.kind == E::SzArray && f.type.children.size() == 1 &&
                                     f.type.children[0].kind == E::Var && f.type.children[0].variable == 0, "keys field type");
                else if (fi == 1) require(f.type.kind == E::SzArray && f.type.children.size() == 1 &&
                                          f.type.children[0].kind == E::Var && f.type.children[0].variable == 1, "values field type");
                else if (fi == 2 || fi == 3) require(f.type.kind == E::I4, "size/version field type");
                else if (fi == 4) require(attr == 0x21u && f.type.kind == E::GenericInst, "comparer field type");
                else require(f.type.kind == E::GenericInst, "view field type");
                ++fi;
            }
            require(fi == expected_fields.size(), "incomplete SortedList`2 field layout");

            plan.kl_type = find_type(col, "", "KeyList", plan.sl_type);
            plan.vl_type = find_type(col, "", "ValueList", plan.sl_type);
            require(col_reader.type_arity(plan.kl_type) == 2 && col_reader.type_arity(plan.vl_type) == 2,
                    "invalid KeyList/ValueList arity");
            for (const uint32_t vt : {plan.kl_type, plan.vl_type}) {
                const auto vr = vt & mask;
                const auto vend = vr == ct.count(2) ? ct.count(4) + 1 : ct.get(2, vr + 1, 4);
                size_t vc = 0;
                for (auto i = ct.get(2, vr, 4); i < vend; ++i) {
                    if (ct.get(4, i, 0) & 0x10u) continue;
                    require(!vc && ct.string(ct.get(4, i, 1)) == "_dict" && ct.get(4, i, 0) == 0x21u,
                            "invalid view _dict field");
                    ++vc;
                }
                require(vc == 1, "invalid view field count");
            }
            plan.sr_type = find_type(col, "System", "SR");
            plan.fx_sr_type = find_type(col, "FxResources.System.Collections", "SR");

            // Locate CoreLib types and service MethodDefs.
            core_obj = find_type(core, "System", "Object");
            core_arr = find_type(core, "System", "Array");
            core_comp = find_type(core, "System.Collections.Generic", "Comparer`1");
            core_eq = find_type(core, "System.Collections.Generic", "EqualityComparer`1");
            core_str_eq = find_type(core, "System.Collections.Generic", "StringEqualityComparer");
            core_sort_helper = find_type(core, "System.Collections.Generic", "ArraySortHelper`1");
            core_gen_sort = find_type(core, "System.Collections.Generic", "GenericArraySortHelper`1");
            core_i32 = find_type(core, "System", "Int32");
            core_str = find_type(core, "System", "String");
            core_arg_ex = find_type(core, "System", "ArgumentException");
            core_arg_oor = find_type(core, "System", "ArgumentOutOfRangeException");
            core_arg_null = find_type(core, "System", "ArgumentNullException");
            core_knf = find_type(core, "System.Collections.Generic", "KeyNotFoundException");
            core_notsup = find_type(core, "System", "NotSupportedException");
            core_sr = find_type(core, "System", "SR");
            core_rh = find_type(core, "System.Runtime.CompilerServices", "RuntimeHelpers");
            core_type = find_type(core, "System", "Type");
            core_rm = find_type(core, "System.Resources", "ResourceManager");
            core_num = find_type(core, "System", "Number");

            {
                // Select exact Array.Copy(Array, Array, int) (not long overload).
                const auto& t = core.tables;
                const auto r = core_arr & mask;
                const auto end = r == t.count(2) ? t.count(6) + 1 : t.get(2, r + 1, 5);
                metadata::MethodSignatureReader cr(core.pe, t);
                plan.m_copy3 = nullptr;
                plan.m_copy5 = nullptr;
                plan.m_clear3 = nullptr;
                for (auto i = t.get(2, r, 5); i < end; ++i) {
                    const auto& m = definition(core, 0x06000000u | i);
                    const auto s = cr.read(m.token);
                    if (s.generic_arity || s.signature.calling_convention) continue;
                    const auto& ch = s.signature.children;
                    if (m.name == "Copy" && ch.size() == 4 && ch[0].kind == E::Void &&
                        ch[1].kind == E::Class && ch[1].type_token == core_arr &&
                        ch[2].kind == E::Class && ch[2].type_token == core_arr && ch[3].kind == E::I4) {
                        require(!plan.m_copy3, "ambiguous Array.Copy(3)");
                        plan.m_copy3 = &m;
                    } else if (m.name == "Copy" && ch.size() == 6 && ch[0].kind == E::Void &&
                               ch[1].kind == E::Class && ch[1].type_token == core_arr && ch[2].kind == E::I4 &&
                               ch[3].kind == E::Class && ch[3].type_token == core_arr &&
                               ch[4].kind == E::I4 && ch[5].kind == E::I4) {
                        require(!plan.m_copy5, "ambiguous Array.Copy(5)");
                        plan.m_copy5 = &m;
                    } else if (m.name == "Clear" && ch.size() == 4 && ch[0].kind == E::Void &&
                               ch[1].kind == E::Class && ch[1].type_token == core_arr &&
                               ch[2].kind == E::I4 && ch[3].kind == E::I4) {
                        require(!plan.m_clear3, "ambiguous Array.Clear(3)");
                        plan.m_clear3 = &m;
                    }
                }
                require(plan.m_copy3 && plan.m_copy5 && plan.m_clear3, "missing CoreLib Array transfer methods");
            }
            plan.m_index_of_4 = &find_method_sig(core, core_arr, "IndexOf",
                {0x10, 1, 4, 8, 0x1d, 0x1e, 0, 0x1e, 0, 8, 8}, 0, "missing Array.IndexOf<T>(4)");
            plan.m_is_ref = &find_method_sig(core, core_rh, "IsReferenceOrContainsReferences", {0x10, 1, 0, 2}, 0,
                "missing RuntimeHelpers.IsReferenceOrContainsReferences");
            plan.m_is_bitwise = &find_method_sig(core, core_rh, "IsBitwiseEquatable", {0x10, 1, 0, 2}, 0,
                "missing RuntimeHelpers.IsBitwiseEquatable");
            plan.m_type_from_handle = &find_method_arity(core, core_type, "GetTypeFromHandle", 1, 0, false);
            {
                // ResourceManager..ctor(Type)
                const auto& t = core.tables;
                const auto r = core_rm & mask;
                const auto end = r == t.count(2) ? t.count(6) + 1 : t.get(2, r + 1, 5);
                metadata::MethodSignatureReader cr(core.pe, t);
                for (auto i = t.get(2, r, 5); i < end; ++i) {
                    const auto& m = definition(core, 0x06000000u | i);
                    const auto s = cr.read(m.token);
                    if (m.name == ".ctor" && s.signature.children.size() == 2 &&
                        s.signature.children[1].kind == E::Class && s.signature.children[1].type_token == core_type) {
                        plan.m_rm_ctor = &m;
                    } else if (m.name == "GetString" && s.signature.children.size() == 2 &&
                               s.signature.children[0].kind == E::String && s.signature.children[1].kind == E::String) {
                        plan.m_rm_get_string = &m;
                    }
                }
                require(plan.m_rm_ctor && plan.m_rm_get_string, "missing ResourceManager services");
            }
            plan.m_str_format2 = &find_method_sig(core, core_str, "Format", {0, 2, 0x0e, 0x0e, 0x1c}, 0,
                "missing String.Format(2)");
            plan.m_str_format3 = &find_method_sig(core, core_str, "Format", {0, 3, 0x0e, 0x0e, 0x1c, 0x1c}, 0,
                "missing String.Format(3)");
            plan.m_core_sr_get_res = &find_method_sig(core, core_sr, "GetResourceString", {0, 1, 0x0e, 0x0e}, 0,
                "missing CoreLib SR.GetResourceString");
            {
                // String.Compare(string, string, StringComparison)
                const auto& t = core.tables;
                const auto r = core_str & mask;
                const auto end = r == t.count(2) ? t.count(6) + 1 : t.get(2, r + 1, 5);
                metadata::MethodSignatureReader cr(core.pe, t);
                for (auto i = t.get(2, r, 5); i < end; ++i) {
                    const auto& m = definition(core, 0x06000000u | i);
                    const auto s = cr.read(m.token);
                    const auto& ch = s.signature.children;
                    if (m.name == "Compare" && !s.generic_arity && !s.signature.calling_convention &&
                        ch.size() == 4 && ch[0].kind == E::I4 && ch[1].kind == E::String &&
                        ch[2].kind == E::String && ch[3].kind == E::ValueType) {
                        plan.m_str_compare3 = &m;
                        break;
                    }
                }
                require(plan.m_str_compare3, "missing String.Compare(3)");
            }
            plan.m_str_length = &find_method_sig(core, core_str, "get_Length", {0x20, 0, 8}, 0,
                "missing String.get_Length");
            plan.m_str_equals_helper = &find_method_sig(core, core_str, "EqualsHelper", {0, 2, 2, 0x0e, 0x0e}, 0,
                "missing String.EqualsHelper");
            plan.m_int32_to_dec = &find_method_sig(core, core_num, "Int32ToDecStr", {0, 1, 0x0e, 8}, 0,
                "missing Number.Int32ToDecStr");
            plan.m_arg_ex2 = &find_method_sig(core, core_arg_ex, ".ctor", {0x20, 2, 1, 0x0e, 0x0e}, 0,
                "missing ArgumentException..ctor(2)");
            plan.m_arg_oor3 = &find_method_sig(core, core_arg_oor, ".ctor", {0x20, 3, 1, 0x0e, 0x1c, 0x0e}, 0,
                "missing ArgumentOutOfRangeException..ctor(3)");
            plan.m_arg_null1 = &find_method_sig(core, core_arg_null, ".ctor", {0x20, 1, 1, 0x0e}, 0,
                "missing ArgumentNullException..ctor(1)");
            plan.m_knf1 = &find_method_sig(core, core_knf, ".ctor", {0x20, 1, 1, 0x0e}, 0,
                "missing KeyNotFoundException..ctor(1)");
            plan.m_notsup1 = &find_method_sig(core, core_notsup, ".ctor", {0x20, 1, 1, 0x0e}, 0,
                "missing NotSupportedException..ctor(1)");
        }

        const Method& lookup_body_method(BodyId id) const {
            switch (id) {
            case SlCtor0: return find_method_sig(col, plan.sl_type, ".ctor", {0x20, 0, 1}, 0x1886);
            case SlCtorCap: return find_method_sig(col, plan.sl_type, ".ctor", {0x20, 1, 1, 8}, 0x1886);
            case SlCtorComp: return find_sl_ctor_comp(false);
            case SlCtorCapComp: return find_sl_ctor_comp(true);
            case SlAdd: return find_method_sig(col, plan.sl_type, "Add", {0x20, 2, 1, 0x13, 0, 0x13, 1}, 0x1e6);
            case SlGetCap: return find_method_sig(col, plan.sl_type, "get_Capacity", {0x20, 0, 8}, 0x886);
            case SlSetCap: return find_method_sig(col, plan.sl_type, "set_Capacity", {0x20, 1, 1, 8}, 0x886);
            case SlGetComp: return find_method_arity(col, plan.sl_type, "get_Comparer", 0, 0, true);
            case SlGetCount: return find_method_sig(col, plan.sl_type, "get_Count", {0x20, 0, 8}, 0x9e6);
            case SlGetKeys: return find_method_arity(col, plan.sl_type, "get_Keys", 0, 0, true);
            case SlGetValues: return find_method_arity(col, plan.sl_type, "get_Values", 0, 0, true);
            case SlGetKeyListHelper: return find_method_arity(col, plan.sl_type, "GetKeyListHelper", 0, 0, true);
            case SlGetValueListHelper: return find_method_arity(col, plan.sl_type, "GetValueListHelper", 0, 0, true);
            case SlClear: return find_method_sig(col, plan.sl_type, "Clear", {0x20, 0, 1}, 0x1e6);
            case SlContainsKey: return find_method_sig(col, plan.sl_type, "ContainsKey", {0x20, 1, 2, 0x13, 0}, 0x1e6);
            case SlContainsValue: return find_method_sig(col, plan.sl_type, "ContainsValue", {0x20, 1, 2, 0x13, 1}, 0x86);
            case SlEnsureCap: return find_method_sig(col, plan.sl_type, "EnsureCapacity", {0x20, 1, 1, 8}, 0x81);
            case SlGetValAt: return find_method_sig(col, plan.sl_type, "GetValueAtIndex", {0x20, 1, 0x13, 1, 8}, 0x86);
            case SlSetValAt: return find_method_sig(col, plan.sl_type, "SetValueAtIndex", {0x20, 2, 1, 8, 0x13, 1}, 0x86);
            case SlGetKeyAt: return find_method_sig(col, plan.sl_type, "GetKeyAtIndex", {0x20, 1, 0x13, 0, 8}, 0x86);
            case SlGetItem: return find_method_sig(col, plan.sl_type, "get_Item", {0x20, 1, 0x13, 1, 0x13, 0}, 0x9e6);
            case SlSetItem: return find_method_sig(col, plan.sl_type, "set_Item", {0x20, 2, 1, 0x13, 0, 0x13, 1}, 0x9e6);
            case SlIndexOfKey: return find_method_sig(col, plan.sl_type, "IndexOfKey", {0x20, 1, 8, 0x13, 0}, 0x86);
            case SlIndexOfValue: return find_method_sig(col, plan.sl_type, "IndexOfValue", {0x20, 1, 8, 0x13, 1}, 0x86);
            case SlInsert: return find_method_sig(col, plan.sl_type, "Insert", {0x20, 3, 1, 8, 0x13, 0, 0x13, 1}, 0x81);
            case SlTryGetValue: return find_method_sig(col, plan.sl_type, "TryGetValue", {0x20, 2, 2, 0x13, 0, 0x10, 0x13, 1}, 0x1e6);
            case SlRemoveAt: return find_method_sig(col, plan.sl_type, "RemoveAt", {0x20, 1, 1, 8}, 0x86);
            case SlRemove: return find_method_sig(col, plan.sl_type, "Remove", {0x20, 1, 2, 0x13, 0}, 0x1e6);
            case SlTrimExcess: return find_method_sig(col, plan.sl_type, "TrimExcess", {0x20, 0, 1}, 0x86);
            case KlCtor: return find_method_arity(col, plan.kl_type, ".ctor", 1, 0, true);
            case KlGetCount: return find_method_sig(col, plan.kl_type, "get_Count", {0x20, 0, 8}, 0x9e6);
            case KlIsReadOnly: return find_method_sig(col, plan.kl_type, "get_IsReadOnly", {0x20, 0, 2}, 0x9e6);
            case KlAdd: return find_method_sig(col, plan.kl_type, "Add", {0x20, 1, 1, 0x13, 0}, 0x1e6);
            case KlClear: return find_method_sig(col, plan.kl_type, "Clear", {0x20, 0, 1}, 0x1e6);
            case KlContains: return find_method_sig(col, plan.kl_type, "Contains", {0x20, 1, 2, 0x13, 0}, 0x1e6);
            case KlCopyTo: return find_method_sig(col, plan.kl_type, "CopyTo", {0x20, 2, 1, 0x1d, 0x13, 0, 8}, 0x1e6);
            case KlInsert: return find_method_sig(col, plan.kl_type, "Insert", {0x20, 2, 1, 8, 0x13, 0}, 0x1e6);
            case KlGetItem: return find_method_sig(col, plan.kl_type, "get_Item", {0x20, 1, 0x13, 0, 8}, 0x9e6);
            case KlSetItem: return find_method_sig(col, plan.kl_type, "set_Item", {0x20, 2, 1, 8, 0x13, 0}, 0x9e6);
            case KlIndexOf: return find_method_sig(col, plan.kl_type, "IndexOf", {0x20, 1, 8, 0x13, 0}, 0x1e6);
            case KlRemove: return find_method_sig(col, plan.kl_type, "Remove", {0x20, 1, 2, 0x13, 0}, 0x1e6);
            case KlRemoveAt: return find_method_sig(col, plan.kl_type, "RemoveAt", {0x20, 1, 1, 8}, 0x1e6);
            case VlCtor: return find_method_arity(col, plan.vl_type, ".ctor", 1, 0, true);
            case VlGetCount: return find_method_sig(col, plan.vl_type, "get_Count", {0x20, 0, 8}, 0x9e6);
            case VlIsReadOnly: return find_method_sig(col, plan.vl_type, "get_IsReadOnly", {0x20, 0, 2}, 0x9e6);
            case VlAdd: return find_method_sig(col, plan.vl_type, "Add", {0x20, 1, 1, 0x13, 1}, 0x1e6);
            case VlClear: return find_method_sig(col, plan.vl_type, "Clear", {0x20, 0, 1}, 0x1e6);
            case VlContains: return find_method_sig(col, plan.vl_type, "Contains", {0x20, 1, 2, 0x13, 1}, 0x1e6);
            case VlCopyTo: return find_method_sig(col, plan.vl_type, "CopyTo", {0x20, 2, 1, 0x1d, 0x13, 1, 8}, 0x1e6);
            case VlInsert: return find_method_sig(col, plan.vl_type, "Insert", {0x20, 2, 1, 8, 0x13, 1}, 0x1e6);
            case VlGetItem: return find_method_sig(col, plan.vl_type, "get_Item", {0x20, 1, 0x13, 1, 8}, 0x9e6);
            case VlSetItem: return find_method_sig(col, plan.vl_type, "set_Item", {0x20, 2, 1, 8, 0x13, 1}, 0x9e6);
            case VlIndexOf: return find_method_sig(col, plan.vl_type, "IndexOf", {0x20, 1, 8, 0x13, 1}, 0x1e6);
            case VlRemove: return find_method_sig(col, plan.vl_type, "Remove", {0x20, 1, 2, 0x13, 1}, 0x1e6);
            case VlRemoveAt: return find_method_sig(col, plan.vl_type, "RemoveAt", {0x20, 1, 1, 8}, 0x1e6);
            case ColSrUsingKeys: return find_method_sig(col, plan.sr_type, "UsingResourceKeys", {0, 0, 2}, 0x93);
            case ColSrGetRes: return find_method_sig(col, plan.sr_type, "GetResourceString", {0, 1, 0x0e, 0x0e}, 0x91);
            case ColSrFormat2: return find_method_sig(col, plan.sr_type, "Format", {0, 2, 0x0e, 0x0e, 0x1c}, 0x93);
            case ColSrGetRM: return find_method_arity(col, plan.sr_type, "get_ResourceManager", 0, 0, false);
            case ColSrSmallCap: return find_method_sig(col, plan.sr_type, "get_ArgumentOutOfRange_SmallCapacity", {0, 0, 0x0e}, 0x893);
            case ColSrDupKey: return find_method_sig(col, plan.sr_type, "get_Argument_AddingDuplicate", {0, 0, 0x0e}, 0x893);
            case ColSrIdxLess: return find_method_sig(col, plan.sr_type, "get_ArgumentOutOfRange_IndexMustBeLess", {0, 0, 0x0e}, 0x893);
            case ColSrNestedWrite: return find_method_sig(col, plan.sr_type, "get_NotSupported_SortedListNestedWrite", {0, 0, 0x0e}, 0x893);
            case ColSrKeySet: return find_method_sig(col, plan.sr_type, "get_NotSupported_KeyCollectionSet", {0, 0, 0x0e}, 0x893);
            case ColSrKeyNotFound: return find_method_sig(col, plan.sr_type, "get_Arg_KeyNotFoundWithKey", {0, 0, 0x0e}, 0x893);
            case CoreObjCtor: return find_method_sig(core, core_obj, ".ctor", {0x20, 0, 1}, 0x1886);
            case CoreArrEmptyKey:
            case CoreArrEmptyVal: return find_method_sig(core, core_arr, "Empty", {0x10, 1, 0, 0x1d, 0x1e, 0}, 0x96);
            case CoreArrMaxLen: return find_method_sig(core, core_arr, "get_MaxLength", {0, 0, 8}, 0x896);
            case CoreCompDefault: return find_method_arity(core, core_comp, "get_Default", 0, 0, false);
            case CoreArrBinSearch: return find_method_arity(core, core_arr, "BinarySearch", 5, 1, false);
            case CoreSortHelperDef: return find_method_arity(core, core_sort_helper, "get_Default", 0, 0, false);
            case CoreGenSortBin5: return find_method_arity(core, core_gen_sort, "BinarySearch", 5, 0, true);
            case CoreGenSortBin4: return find_method_arity(core, core_gen_sort, "BinarySearch", 4, 0, false);
            case CoreInt32CompareTo: return find_method_sig(core, core_i32, "CompareTo", {0x20, 1, 8, 8}, 0x1e6);
            case CoreStringCompareTo: return find_method_sig(core, core_str, "CompareTo", {0x20, 1, 8, 0x0e}, 0x1e6);
            case CoreArrIndexOfStr: return *plan.m_index_of_4;
            case CoreEqCompDefault: return find_method_arity(core, core_eq, "get_Default", 0, 0, false);
            case CoreEqCompIndexOf: return find_method_sig(core, core_eq, "IndexOf", {0x20, 4, 8, 0x1d, 0x13, 0, 0x13, 0, 8, 8}, 0x3c3);
            case CoreStrEqEquals: return find_method_sig(core, core_str_eq, "Equals", {0x20, 2, 2, 0x0e, 0x0e}, 0xc6);
            case CoreStringEquals2: return find_method_sig(core, core_str, "Equals", {0, 2, 2, 0x0e, 0x0e}, 0x96);
            case CoreThrowIfNeg: return find_method_sig(core, core_arg_oor, "ThrowIfNegative", {0x10, 1, 2, 1, 0x1e, 0, 0x0e}, 0x96);
            case CoreInt32IsNeg: return find_method_sig(core, core_i32, "IsNegative", {0, 1, 2, 8}, 0x96);
            case CoreThrowNeg: return find_method_sig(core, core_arg_oor, "ThrowNegative", {0x10, 1, 2, 1, 0x1e, 0, 0x0e}, 0x91);
            case CoreThrowIfNull: return find_method_sig(core, core_arg_null, "ThrowIfNull", {0, 2, 1, 0x1c, 0x0e}, 0x96);
            case CoreThrowNull: return find_method_sig(core, core_arg_null, "Throw", {0, 1, 1, 0x0e}, 0x93);
            case CoreInt32ToStr: return find_method_sig(core, core_i32, "ToString", {0x20, 0, 0x0e}, 0xc6);
            case CoreStrToStr: return find_method_sig(core, core_str, "ToString", {0x20, 0, 0x0e}, 0xc6);
            case CoreSrUsingKeys: return find_method_sig(core, core_sr, "UsingResourceKeys", {0, 0, 2}, 0x93);
            case CoreSrFormat3: return find_method_sig(core, core_sr, "Format", {0, 3, 0x0e, 0x0e, 0x1c, 0x1c}, 0x93);
            case CoreSrMustBeNonNeg: return find_method_sig(core, core_sr, "get_ArgumentOutOfRange_Generic_MustBeNonNegative", {0, 0, 0x0e}, 0x893);
            default: throw metadata::ParseError{5, 0, "unknown SortedList body"};
            }
        }

        const Method& find_sl_ctor_comp(bool with_cap) const {
            const auto& t = col.tables;
            const auto r = plan.sl_type & mask;
            const auto end = r == t.count(2) ? t.count(6) + 1 : t.get(2, r + 1, 5);
            metadata::MethodSignatureReader rd(col.pe, t);
            const Method* found = nullptr;
            for (auto i = t.get(2, r, 5); i < end; ++i) {
                if (t.string(t.get(6, i, 3)) != ".ctor") continue;
                const auto& m = definition(col, 0x06000000u | i);
                const auto s = rd.read(m.token);
                const auto& c = s.signature.children;
                if (s.generic_arity || s.signature.calling_convention != 0x20) continue;
                if (with_cap) {
                    if (c.size() == 3 && c[1].kind == E::I4 && c[2].kind == E::GenericInst) {
                        require(!found, "ambiguous SortedList(int, IComparer)");
                        found = &m;
                    }
                } else {
                    if (c.size() == 2 && c[1].kind == E::GenericInst &&
                        c[1].children.size() == 2) { // IComparer<TKey> has 1 generic arg (+ head = 2)
                        require(!found, "ambiguous SortedList(IComparer)");
                        found = &m;
                    }
                }
            }
            require(found, "missing SortedList comparer constructor");
            return *found;
        }

        void bind_array_move(std::shared_ptr<LinkedListItem::ArrayMove>& slot, const Method& caller,
                             const Instruction& site, const Method& target,
                             LinkedListItem::ArrayMove::Op op, bool refs) {
            if (slot) return;
            using Move = LinkedListItem::ArrayMove;
            auto mv = std::make_shared<Move>();
            if (op == Move::ClearRange) {
                Move::Binder b(*mv, core);
                b.body(Move::ClearRange, target);
                const interp::Options options;
                interp::Result checked;
                Move::Execution run{*mv, &b, nullptr, {}, {}, checked, options, nullptr};
                run.references = refs;
                const Move::Args cargs{{{Move::Tag::Array}, {Move::Tag::Dst, 0}, {Move::Tag::Count, 0}}};
                run.run(Move::ClearRange, 1, cargs);
                require(!checked.status && mv->bodies[Move::ClearRange].method &&
                        mv->bodies[Move::ClearRefs].method, "incomplete Array.Clear reference plan");
            } else {
                Move::Binder b(*mv, core);
                b.body(op, target);
                const interp::Options options;
                interp::Result checked;
                Move::Execution run{*mv, &b, nullptr, {}, {}, checked, options, nullptr};
                run.references = refs;
                const Move::Args full{{{Move::Tag::Array}, {Move::Tag::Src, 0}, {Move::Tag::Array, 1},
                                       {Move::Tag::Dst, 0}, {Move::Tag::Count, 0}}};
                const Move::Args prefix{{{Move::Tag::Array}, {Move::Tag::Array, 1}, {Move::Tag::Count, 0}}};
                run.run(op, 1, op == Move::Copy ? full : prefix);
                require(!checked.status, "invalid Array.Copy plan");
                if (refs) {
                    for (Move::Op k : {op, Move::Same, Move::Vector, Move::Length, Move::Contains,
                                       Move::Bulk, Move::Batch})
                        require(mv->bodies[k].method, "missing reference Array.Copy body");
                } else {
                    for (Move::Op k : {op, Move::Same, Move::Vector, Move::Length, Move::Contains,
                                       Move::Move, Move::Pin, Move::Alignment})
                        require(mv->bodies[k].method, "missing scalar Array.Copy body");
                }
            }
            (void)caller;
            (void)site;
            slot = std::move(mv);
        }

        void bind_body(BodyId id) {
            auto& b = plan.bodies[id];
            if (b.bound) return;
            const bool in_core = id >= CoreObjCtor;
            const Module& mod = in_core ? core : col;
            const Method& m = id == SlCtorComp ? find_sl_ctor_comp(false) :
                              id == SlCtorCapComp ? find_sl_ctor_comp(true) :
                              lookup_body_method(id);
            const auto& t = mod.tables;
            const auto header = mod.pe.method_body(m.rva, t.offset(6, m.token & mask, 0),
                                                   {t.count(1), t.count(2), t.count(27)});
            const bool allow_eh = (id == ColSrGetRes || id == CoreGenSortBin5);
            require((allow_eh || (!m.has_sections && !header.has_sections)) &&
                    header.il.offset == m.il_offset && header.il.size == m.il_size &&
                    m.il_size && m.il_size <= 512 &&
                    header.local_signature == m.local_signature &&
                    header.max_stack == m.max_stack && m.max_stack <= sl_stack_limit &&
                    m.local_count <= sl_max_locals && !(m.impl_flags & ~0x0348u),
                    "unsupported SortedList method frame");
            b.in_core = in_core;
            b.bound = true;
            b.fn.origin = &mod.image;
            b.fn.owner = mod.owners.at(m.token);
            b.fn.method = &m;
            decode(mod, b.fn);
            b.edges.resize(b.fn.code.size());
            verify_and_bind_body(id);
        }

        Edge call_body_edge(BodyId target_id) {
            bind_body(target_id);
            const auto& tb = plan.bodies[target_id];
            return {EdgeKind::CallBody, target_id, tb.fn.origin, tb.fn.method, tb.fn.method->token};
        }

        Edge resolve_field(BodyId id, const Instruction& ins) {
            const bool in_core = id >= CoreObjCtor;
            const Module& mod = in_core ? core : col;
            const auto& t = mod.tables;
            const uint32_t tok = ins.operand;
            if (!in_core) {
                if (tok >> 24 == 4) {
                    const auto row = tok & mask;
                    require(row && row <= t.count(4) && col.owners.at(tok) == plan.sr_type,
                            "unexpected Collections FieldDef");
                    const auto name = t.string(t.get(4, row, 1));
                    if (id == ColSrUsingKeys && ins.op == 0x7e && name == "s_usingResourceKeys")
                        return {EdgeKind::FieldSrUsingKeys};
                    if (id == ColSrGetRM && (ins.op == 0x7e || ins.op == 0x80) && name == "s_resourceManager")
                        return {EdgeKind::FieldSrResourceManager};
                    throw metadata::ParseError{5, 0, "unapproved SR field"};
                }
                require(tok >> 24 == 10, "expected MemberRef field in Collections");
                const auto rid = tok & mask;
                const auto name = t.string(t.get(10, rid, 1));
                if (match_member_ref_owner(col, tok, plan.sl_type)) {
                    if (name == "keys") return {EdgeKind::FieldKeys};
                    if (name == "values") return {EdgeKind::FieldValues};
                    if (name == "_size") return {EdgeKind::FieldSize};
                    if (name == "version") return {EdgeKind::FieldVersion};
                    if (name == "comparer") return {EdgeKind::FieldComparer};
                    if (name == "keyList") return {EdgeKind::FieldKeyList};
                    if (name == "valueList") return {EdgeKind::FieldValueList};
                } else if (match_member_ref_owner(col, tok, plan.kl_type) && name == "_dict") {
                    return {EdgeKind::FieldKeyListDict};
                } else if (match_member_ref_owner(col, tok, plan.vl_type) && name == "_dict") {
                    return {EdgeKind::FieldValueListDict};
                }
                throw metadata::ParseError{5, 0, "unexpected SortedList field access"};
            }
            // CoreLib static fields
            if (tok >> 24 == 4) {
                const auto row = tok & mask;
                require(id == CoreSrUsingKeys && ins.op == 0x7e && row && row <= t.count(4) &&
                        core.owners.at(tok) == core_sr && t.string(t.get(4, row, 1)) == "s_usingResourceKeys",
                        "unexpected CoreLib FieldDef");
                return {EdgeKind::FieldCoreSrUsingKeys};
            }
            require(tok >> 24 == 10 && ins.op == 0x7e, "expected CoreLib static MemberRef field");
            const auto rid = tok & mask;
            const auto name = t.string(t.get(10, rid, 1));
            if (id == CoreArrEmptyKey || id == CoreArrEmptyVal) {
                require(name == "Value", "unexpected EmptyArray field");
                return {EdgeKind::FieldCoreEmptyArray};
            }
            if (id == CoreSortHelperDef && name == "s_defaultArraySortHelper")
                return {EdgeKind::FieldCoreSortHelper};
            if (id == CoreCompDefault && name == "<Default>k__BackingField")
                return {EdgeKind::FieldCoreComparerDefault};
            if (id == CoreEqCompDefault && name == "<Default>k__BackingField")
                return {EdgeKind::FieldCoreEqCompDefault};
            throw metadata::ParseError{5, 0, "unexpected CoreLib field"};
        }

        Edge resolve_call(BodyId id, const Instruction& ins) {
            const bool in_core = id >= CoreObjCtor;
            const Module& mod = in_core ? core : col;
            const auto& t = mod.tables;
            const uint32_t tok = ins.operand;
            const auto& caller = *plan.bodies[id].fn.method;

            if (!in_core) {
                // MethodDef inside System.Collections.dll (System.SR helpers)
                if (tok >> 24 == 6) {
                    const auto& target = definition(col, tok);
                    require(col.owners.at(tok) == plan.sr_type, "unexpected Collections MethodDef callee");
                    const auto& name = target.name;
                    if (name == "UsingResourceKeys") return call_body_edge(ColSrUsingKeys);
                    if (name == "GetResourceString") return call_body_edge(ColSrGetRes);
                    if (name == "Format" && target.parameter_count == 2) return call_body_edge(ColSrFormat2);
                    if (name == "get_ResourceManager") return call_body_edge(ColSrGetRM);
                    if (name == "get_ArgumentOutOfRange_SmallCapacity") return call_body_edge(ColSrSmallCap);
                    if (name == "get_Argument_AddingDuplicate") return call_body_edge(ColSrDupKey);
                    if (name == "get_ArgumentOutOfRange_IndexMustBeLess") return call_body_edge(ColSrIdxLess);
                    if (name == "get_NotSupported_SortedListNestedWrite") return call_body_edge(ColSrNestedWrite);
                    if (name == "get_NotSupported_KeyCollectionSet") return call_body_edge(ColSrKeySet);
                    if (name == "get_Arg_KeyNotFoundWithKey") return call_body_edge(ColSrKeyNotFound);
                    throw metadata::ParseError{5, 0, "unapproved Collections SR callee"};
                }
                // MethodSpec in System.Collections.dll
                if (tok >> 24 == 43) {
                    const auto spec = metadata::read_method_spec(col.pe, t, tok, {2, 0});
                    require(spec.method_token >> 24 == 10 && spec.arguments.size() == 1, "invalid Collections MethodSpec");
                    const auto mrid = spec.method_token & mask;
                    const auto mname = t.string(t.get(10, mrid, 1));
                    const auto& arg = spec.arguments[0];
                    if (mname == "Empty" && match_ref_parent(col, spec.method_token, "System", "Array")) {
                        require(arg.kind == E::Var && arg.variable <= 1, "invalid Array.Empty<T> arg");
                        return call_body_edge(arg.variable == 0 ? CoreArrEmptyKey : CoreArrEmptyVal);
                    }
                    if (mname == "ThrowIfNegative" &&
                        match_ref_parent(col, spec.method_token, "System", "ArgumentOutOfRangeException")) {
                        require(arg.kind == E::I4, "invalid ThrowIfNegative<int>");
                        return call_body_edge(CoreThrowIfNeg);
                    }
                    if (mname == "BinarySearch" && match_ref_parent(col, spec.method_token, "System", "Array")) {
                        require(arg.kind == E::Var && arg.variable == 0, "invalid BinarySearch<TKey>");
                        return call_body_edge(CoreArrBinSearch);
                    }
                    if (mname == "IndexOf" && match_ref_parent(col, spec.method_token, "System", "Array")) {
                        require(arg.kind == E::Var && arg.variable == 1, "invalid IndexOf<TValue>");
                        if (plan.val_is_str()) return call_body_edge(CoreArrIndexOfStr);
                        if (!plan.index_of_int) {
                            const LinkedTarget target{&core.image, plan.m_index_of_4, {{}, {8}}};
                            plan.index_of_int = std::make_shared<LinkedListItem>(core, target);
                        }
                        return {EdgeKind::SvcArrIndexOfInt, BodyCount, &core.image, plan.m_index_of_4, tok};
                    }
                    if (mname == "IsReferenceOrContainsReferences" &&
                        match_ref_parent(col, spec.method_token, "System.Runtime.CompilerServices", "RuntimeHelpers")) {
                        require(arg.kind == E::Var && arg.variable <= 1, "invalid IsReferenceOrContainsReferences");
                        return {arg.variable == 0 ? EdgeKind::SvcIsRefKey : EdgeKind::SvcIsRefVal,
                                BodyCount, &core.image, plan.m_is_ref, tok};
                    }
                    throw metadata::ParseError{5, 0, "unapproved Collections MethodSpec"};
                }
                // MemberRef in System.Collections.dll
                require(tok >> 24 == 10, "expected MemberRef call in Collections");
                const auto rid = tok & mask;
                const auto name = t.string(t.get(10, rid, 1));
                const auto blob = t.blob(t.get(10, rid, 2));
                if (match_member_ref_owner(col, tok, plan.sl_type)) {
                    if (name == ".ctor" && match_blob(col, blob, {0x20, 0, 1})) return call_body_edge(SlCtor0);
                    if (name == ".ctor" && blob.size > 3) return call_body_edge(SlCtorComp);
                    if (name == "set_Capacity") return call_body_edge(SlSetCap);
                    if (name == "EnsureCapacity") return call_body_edge(SlEnsureCap);
                    if (name == "Insert") return call_body_edge(SlInsert);
                    if (name == "IndexOfKey") return call_body_edge(SlIndexOfKey);
                    if (name == "IndexOfValue") return call_body_edge(SlIndexOfValue);
                    if (name == "ContainsKey") return call_body_edge(SlContainsKey);
                    if (name == "ContainsValue") return call_body_edge(SlContainsValue);
                    if (name == "RemoveAt") return call_body_edge(SlRemoveAt);
                    if (name == "get_Count") return call_body_edge(SlGetCount);
                    if (name == "GetKeyAtIndex") return call_body_edge(SlGetKeyAt);
                    if (name == "GetValueAtIndex") return call_body_edge(SlGetValAt);
                    if (name == "GetKeyListHelper") return call_body_edge(SlGetKeyListHelper);
                    if (name == "GetValueListHelper") return call_body_edge(SlGetValueListHelper);
                    throw metadata::ParseError{5, 0, "unapproved SortedList internal callee"};
                }
                if (match_member_ref_owner(col, tok, plan.kl_type) && name == ".ctor" && ins.op == 0x73) {
                    bind_body(KlCtor);
                    return {EdgeKind::NewKeyList, KlCtor, &col.image, plan.bodies[KlCtor].fn.method, tok};
                }
                if (match_member_ref_owner(col, tok, plan.vl_type) && name == ".ctor" && ins.op == 0x73) {
                    bind_body(VlCtor);
                    return {EdgeKind::NewValueList, VlCtor, &col.image, plan.bodies[VlCtor].fn.method, tok};
                }
                if (name == ".ctor" && match_ref_parent(col, tok, "System", "Object"))
                    return call_body_edge(CoreObjCtor);
                if (name == "get_Default" && match_ref_parent(col, tok, "System.Collections.Generic", "Comparer`1"))
                    return call_body_edge(CoreCompDefault);
                if (name == "get_MaxLength" && match_ref_parent(col, tok, "System", "Array"))
                    return call_body_edge(CoreArrMaxLen);
                if (name == "ThrowIfNull" && match_ref_parent(col, tok, "System", "ArgumentNullException"))
                    return call_body_edge(CoreThrowIfNull);
                if (name == "ToString" && match_ref_parent(col, tok, "System", "Object") && ins.constraint) {
                    return call_body_edge(plan.key_is_str() ? CoreStrToStr : CoreInt32ToStr);
                }
                if (name == "Copy" && match_ref_parent(col, tok, "System", "Array")) {
                    const auto sig = metadata::MethodSignatureReader(col.pe, t).read(tok);
                    const auto arity = sig.signature.children.size();
                    if (arity == 4) {
                        // 3-arg Array.Copy in set_Capacity: IL_0055 is keys, IL_0067 is values.
                        require(id == SlSetCap, "unexpected 3-arg Array.Copy caller");
                        const bool is_keys = ins.il < 0x5A;
                        if (is_keys) {
                            bind_array_move(plan.copy3_key, caller, ins, *plan.m_copy3,
                                            LinkedListItem::ArrayMove::Prefix, plan.key_is_str());
                            return {EdgeKind::SvcArrCopy3Key, BodyCount, &core.image, plan.m_copy3, tok};
                        }
                        bind_array_move(plan.copy3_val, caller, ins, *plan.m_copy3,
                                        LinkedListItem::ArrayMove::Prefix, plan.val_is_str());
                        return {EdgeKind::SvcArrCopy3Val, BodyCount, &core.image, plan.m_copy3, tok};
                    }
                    if (arity == 6) {
                        if (id == KlCopyTo) {
                            bind_array_move(plan.copy5_key, caller, ins, *plan.m_copy5,
                                            LinkedListItem::ArrayMove::Copy, plan.key_is_str());
                            return {EdgeKind::SvcArrCopy5KeyToDest, BodyCount, &core.image, plan.m_copy5, tok};
                        }
                        if (id == VlCopyTo) {
                            bind_array_move(plan.copy5_val, caller, ins, *plan.m_copy5,
                                            LinkedListItem::ArrayMove::Copy, plan.val_is_str());
                            return {EdgeKind::SvcArrCopy5ValToDest, BodyCount, &core.image, plan.m_copy5, tok};
                        }
                        require(id == SlInsert || id == SlRemoveAt, "unexpected 5-arg Array.Copy caller");
                        const bool is_keys = (id == SlInsert) ? (ins.il < 0x44) : (ins.il < 0x57);
                        if (is_keys) {
                            bind_array_move(plan.copy5_key, caller, ins, *plan.m_copy5,
                                            LinkedListItem::ArrayMove::Copy, plan.key_is_str());
                            return {EdgeKind::SvcArrCopy5Key, BodyCount, &core.image, plan.m_copy5, tok};
                        }
                        bind_array_move(plan.copy5_val, caller, ins, *plan.m_copy5,
                                        LinkedListItem::ArrayMove::Copy, plan.val_is_str());
                        return {EdgeKind::SvcArrCopy5Val, BodyCount, &core.image, plan.m_copy5, tok};
                    }
                    throw metadata::ParseError{5, 0, "unexpected Array.Copy overload"};
                }
                if (name == "Clear" && match_ref_parent(col, tok, "System", "Array")) {
                    require(id == SlClear, "unexpected Array.Clear caller");
                    const bool is_keys = ins.il < 0x27;
                    if (is_keys) {
                        if (plan.key_is_str())
                            bind_array_move(plan.clear_key, caller, ins, *plan.m_clear3,
                                            LinkedListItem::ArrayMove::ClearRange, true);
                        return {EdgeKind::SvcArrClearKey, BodyCount, &core.image, plan.m_clear3, tok};
                    }
                    if (plan.val_is_str())
                        bind_array_move(plan.clear_val, caller, ins, *plan.m_clear3,
                                        LinkedListItem::ArrayMove::ClearRange, true);
                    return {EdgeKind::SvcArrClearVal, BodyCount, &core.image, plan.m_clear3, tok};
                }
                if (id == ColSrGetRM && name == "GetTypeFromHandle" && match_ref_parent(col, tok, "System", "Type"))
                    return {EdgeKind::SvcTypeFromHandle, BodyCount, &core.image, plan.m_type_from_handle, tok};
                if (id == ColSrGetRM && name == ".ctor" && ins.op == 0x73 &&
                    match_ref_parent(col, tok, "System.Resources", "ResourceManager"))
                    return {EdgeKind::SvcRmCtor, BodyCount, &core.image, plan.m_rm_ctor, tok};
                if (id == ColSrGetRes && name == "GetString" &&
                    match_ref_parent(col, tok, "System.Resources", "ResourceManager"))
                    return {EdgeKind::SvcRmGetString, BodyCount, &core.image, plan.m_rm_get_string, tok};
                if (id == ColSrFormat2 && name == "Format" && match_ref_parent(col, tok, "System", "String"))
                    return {EdgeKind::SvcColStringFormat2, BodyCount, &core.image, plan.m_str_format2, tok};
                if (ins.op == 0x73 && name == ".ctor") {
                    if (match_ref_parent(col, tok, "System", "ArgumentException") &&
                        match_blob(col, blob, {0x20, 2, 1, 0x0e, 0x0e}))
                        return {EdgeKind::SvcCtorArgEx2, BodyCount, &core.image, plan.m_arg_ex2, tok};
                    if (match_ref_parent(col, tok, "System", "ArgumentOutOfRangeException") &&
                        match_blob(col, blob, {0x20, 3, 1, 0x0e, 0x1c, 0x0e}))
                        return {EdgeKind::SvcCtorArgOutOfRange3, BodyCount, &core.image, plan.m_arg_oor3, tok};
                    if (match_ref_parent(col, tok, "System.Collections.Generic", "KeyNotFoundException") &&
                        match_blob(col, blob, {0x20, 1, 1, 0x0e}))
                        return {EdgeKind::SvcCtorKeyNotFound1, BodyCount, &core.image, plan.m_knf1, tok};
                    if (match_ref_parent(col, tok, "System", "NotSupportedException") &&
                        match_blob(col, blob, {0x20, 1, 1, 0x0e}))
                        return {EdgeKind::SvcCtorNotSupported1, BodyCount, &core.image, plan.m_notsup1, tok};
                }
                throw metadata::ParseError{5, 0, "unapproved Collections external call"};
            }

            // CoreLib calls
            if (tok >> 24 == 6) {
                const auto& target = definition(core, tok);
                const auto owner = core.owners.at(tok);
                if (id == CoreThrowIfNull && owner == core_arg_null && target.name == "Throw")
                    return call_body_edge(CoreThrowNull);
                if (id == CoreThrowNull && ins.op == 0x73 && &target == plan.m_arg_null1) {
                    if (!plan.core_resources.count(u"ArgumentNull_Generic"))
                        plan.core_resources[u"ArgumentNull_Generic"] = linked_resource(core, u"ArgumentNull_Generic");
                    return {EdgeKind::SvcCtorArgNull1, BodyCount, &core.image, plan.m_arg_null1, tok};
                }
                if (id == CoreThrowNeg) {
                    if (owner == core_sr && target.name == "get_ArgumentOutOfRange_Generic_MustBeNonNegative")
                        return call_body_edge(CoreSrMustBeNonNeg);
                    if (owner == core_sr && target.name == "Format" && target.parameter_count == 3)
                        return call_body_edge(CoreSrFormat3);
                    if (ins.op == 0x73 && &target == plan.m_arg_oor3)
                        return {EdgeKind::SvcCtorArgOutOfRange3, BodyCount, &core.image, plan.m_arg_oor3, tok};
                }
                if (id == CoreSrMustBeNonNeg && &target == plan.m_core_sr_get_res)
                    return {EdgeKind::SvcCoreSrGetRes, BodyCount, &core.image, plan.m_core_sr_get_res, tok};
                if (id == CoreSrFormat3) {
                    if (owner == core_sr && target.name == "UsingResourceKeys")
                        return call_body_edge(CoreSrUsingKeys);
                    if (&target == plan.m_str_format3)
                        return {EdgeKind::SvcCoreStringFormat3, BodyCount, &core.image, plan.m_str_format3, tok};
                }
                if (id == CoreStringCompareTo && &target == plan.m_str_compare3)
                    return {EdgeKind::SvcStringCompare, BodyCount, &core.image, plan.m_str_compare3, tok};
                if (id == CoreStrEqEquals && owner == core_str && target.name == "Equals" && target.parameter_count == 2)
                    return call_body_edge(CoreStringEquals2);
                if (id == CoreStringEquals2) {
                    if (&target == plan.m_str_length)
                        return {EdgeKind::SvcStringLength, BodyCount, &core.image, plan.m_str_length, tok};
                    if (&target == plan.m_str_equals_helper)
                        return {EdgeKind::SvcStringEqualsHelper, BodyCount, &core.image, plan.m_str_equals_helper, tok};
                }
                if (id == CoreInt32ToStr && &target == plan.m_int32_to_dec)
                    return {EdgeKind::SvcInt32ToDecStr, BodyCount, &core.image, plan.m_int32_to_dec, tok};
                // Unreachable ThrowHelper branches in Array.BinarySearch / Array.IndexOf (caller guarantees valid bounds).
                if ((id == CoreArrBinSearch || id == CoreArrIndexOfStr || id == CoreGenSortBin5) &&
                    t.string(t.get(2, owner & mask, 2)) == "System" &&
                    t.string(t.get(2, owner & mask, 1)) == "ThrowHelper") {
                    return {EdgeKind::None, BodyCount, &core.image, &target, tok};
                }
                throw metadata::ParseError{5, 0, "unapproved CoreLib MethodDef callee"};
            }
            if (tok >> 24 == 43) {
                const auto spec = metadata::read_method_spec(core.pe, t, tok, {1, 1});
                const auto& target = definition(core, spec.method_token);
                if (id == CoreThrowIfNeg && core.owners.at(target.token) == core_arg_oor &&
                    target.name == "ThrowNegative")
                    return call_body_edge(CoreThrowNeg);
                if (id == CoreArrIndexOfStr && &target == plan.m_is_bitwise)
                    return {EdgeKind::SvcIsBitwiseEqStr, BodyCount, &core.image, plan.m_is_bitwise, tok};
                throw metadata::ParseError{5, 0, "unapproved CoreLib MethodSpec callee"};
            }
            require(tok >> 24 == 10, "expected CoreLib MemberRef callee");
            const auto rid = tok & mask;
            const auto name = t.string(t.get(10, rid, 1));
            if (id == CoreArrBinSearch) {
                if (name == "get_Default" && match_ref_parent(core, tok, "System.Collections.Generic", "ArraySortHelper`1"))
                    return call_body_edge(CoreSortHelperDef);
                if (name == "BinarySearch" && match_ref_parent(core, tok, "System.Collections.Generic", "IArraySortHelper`1"))
                    return call_body_edge(CoreGenSortBin5);
            }
            if (id == CoreGenSortBin5) {
                if (name == "get_Default" && match_ref_parent(core, tok, "System.Collections.Generic", "Comparer`1"))
                    return call_body_edge(CoreCompDefault);
                if (name == "BinarySearch" && match_ref_parent(core, tok, "System.Collections.Generic", "GenericArraySortHelper`1"))
                    return call_body_edge(CoreGenSortBin4);
                if (name == "InternalBinarySearch" && match_ref_parent(core, tok, "System.Collections.Generic", "ArraySortHelper`1"))
                    return {EdgeKind::None}; // Unreachable with default comparer.
            }
            if (id == CoreGenSortBin4 && name == "CompareTo" && ins.constraint &&
                match_ref_parent(core, tok, "System", "IComparable`1")) {
                return call_body_edge(plan.key_is_str() ? CoreStringCompareTo : CoreInt32CompareTo);
            }
            if (id == CoreArrIndexOfStr) {
                if (name == "get_Default" && match_ref_parent(core, tok, "System.Collections.Generic", "EqualityComparer`1"))
                    return call_body_edge(CoreEqCompDefault);
                if (name == "IndexOf" && match_ref_parent(core, tok, "System.Collections.Generic", "EqualityComparer`1"))
                    return call_body_edge(CoreEqCompIndexOf);
            }
            if (id == CoreEqCompIndexOf && name == "Equals" &&
                match_ref_parent(core, tok, "System.Collections.Generic", "EqualityComparer`1")) {
                return call_body_edge(CoreStrEqEquals);
            }
            if (id == CoreThrowIfNeg && name == "IsNegative" && ins.constraint &&
                match_ref_parent(core, tok, "System.Numerics", "INumberBase`1")) {
                return call_body_edge(CoreInt32IsNeg);
            }
            throw metadata::ParseError{5, 0, "unapproved CoreLib MemberRef callee"};
        }

        void verify_and_bind_body(BodyId id) {
            auto& b = plan.bodies[id];
            const bool in_core = b.in_core;
            const Module& mod = in_core ? core : col;
            const auto& code = b.fn.code;
            require(!code.empty(), "empty SortedList body");

            // Check that every reachable instruction uses only verified opcodes and bind every edge.
            // Note: in ColSrFormat2 / CoreSrFormat3, the UsingResourceKeys()==true branch is dead
            // because UsingResourceKeys() is always false; in CoreArrIndexOfStr, the IsBitwiseEquatable<string>()==true
            // branch is dead because IsBitwiseEquatable<string>() is false!
            // Verify reachable instructions cleanly via worklist!
            std::vector<bool> reached(code.size(), false);
            std::vector<size_t> worklist;
            const auto visit = [&](size_t pc) {
                require(pc < code.size(), "SortedList branch target out of bounds");
                if (!reached[pc]) {
                    reached[pc] = true;
                    worklist.push_back(pc);
                }
            };
            visit(0);
            bool saw_term = false;
            while (!worklist.empty()) {
                const size_t pc = worklist.back();
                worklist.pop_back();
                const auto& ins = code[pc];
                const auto op = ins.op;
                require(!ins.tail && !ins.alignment && !ins.is_volatile, "unsupported prefix in SortedList IL");
                if (ins.read_only) require(op == 0x8f && id == CoreGenSortBin4, "unexpected readonly prefix");
                if (ins.constraint) {
                    require((op == 0x6f && (id == SlGetItem || id == CoreGenSortBin4)) ||
                            (op == 0x28 && id == CoreThrowIfNeg), "unexpected constrained prefix");
                }
                const bool prev_is_using_keys = (pc > 0 && code[pc - 1].op == 0x28 &&
                    (b.edges[pc - 1].callee == ColSrUsingKeys || b.edges[pc - 1].callee == CoreSrUsingKeys));
                const bool prev_is_bitwise = (pc > 0 && code[pc - 1].op == 0x28 &&
                    b.edges[pc - 1].kind == EdgeKind::SvcIsBitwiseEqStr);
                const bool prev_is_ref_key = (pc > 0 && code[pc - 1].op == 0x28 &&
                    b.edges[pc - 1].kind == EdgeKind::SvcIsRefKey);
                const bool prev_is_ref_val = (pc > 0 && code[pc - 1].op == 0x28 &&
                    b.edges[pc - 1].kind == EdgeKind::SvcIsRefVal);

                switch (op) {
                case 0x00: // nop
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: // ldarg*
                case 0x0f: // ldarga.s
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: // ldloc*
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: // stloc*
                case 0x12: // ldloca.s
                case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
                case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20: case 0x23: // ldc*
                case 0x25: case 0x26: // dup, pop
                case 0x4a: // ldind.i4
                case 0x58: case 0x59: case 0x5a: case 0x63: case 0x66: // add, sub, mul, shr, not
                case 0x69: case 0x6a: case 0x6c: case 0x6e: // conv.i4, conv.i8, conv.r8, conv.u8
                case 0x81: case 0x8c: case 0x8d: case 0x8e: case 0x8f: case 0xa3: case 0xa4: // stobj, box, newarr, ldlen, ldelema, ldelem, stelem
                case 0xfe01: case 0xfe02: case 0xfe04: case 0xfe15: // ceq, cgt, clt, initobj
                    visit(pc + 1);
                    break;
                case 0x72: { // ldstr
                    const auto text = metadata::UserStringHeap(mod.pe).read(
                        ins.operand, b.fn.method->il_offset + ins.il + 1, 1024);
                    b.literals[pc] = text;
                    if (id >= ColSrSmallCap && id <= ColSrKeyNotFound) {
                        plan.col_resources[text] = linked_resource(col, plan.fx_sr_type, text);
                    } else if (id == CoreSrMustBeNonNeg) {
                        plan.core_resources[text] = linked_resource(core, text);
                    }
                    visit(pc + 1);
                    break;
                }
                case 0xd0: { // ldtoken
                    require(id == ColSrGetRM && ins.operand == plan.fx_sr_type, "unexpected ldtoken");
                    visit(pc + 1);
                    break;
                }
                case 0x7b: case 0x7d: case 0x7e: case 0x80:
                    b.edges[pc] = resolve_field(id, ins);
                    visit(pc + 1);
                    break;
                case 0x28: case 0x6f: case 0x73:
                    b.edges[pc] = resolve_call(id, ins);
                    visit(pc + 1);
                    break;
                case 0x10: // starg.s
                    require(id == CoreGenSortBin5, "unexpected starg");
                    visit(pc + 1);
                    break;
                case 0x2a: // ret
                case 0x7a: // throw
                    saw_term = true;
                    break;
                case 0x2b: case 0x38: case 0xde: // br.s, br, leave.s
                    visit(ins.target);
                    break;
                case 0x2c: case 0x39: // brfalse.s, brfalse
                    if (prev_is_using_keys || prev_is_bitwise) {
                        // Condition is provably false (0): brfalse ALWAYS taken!
                        visit(ins.target);
                    } else if (prev_is_ref_key) {
                        visit(plan.key_is_str() ? pc + 1 : ins.target);
                    } else if (prev_is_ref_val) {
                        visit(plan.val_is_str() ? pc + 1 : ins.target);
                    } else {
                        visit(pc + 1);
                        visit(ins.target);
                    }
                    break;
                case 0x2d: case 0x3a: // brtrue.s, brtrue
                case 0x2e: case 0x3b: // beq.s, beq
                case 0x2f: case 0x3c: // bge.s, bge
                case 0x30: case 0x3d: // bgt.s, bgt
                case 0x31: case 0x3e: // ble.s, ble
                case 0x32: case 0x3f: // blt.s, blt
                case 0x33: case 0x40: // bne.un.s, bne.un
                case 0x34: case 0x41: // bge.un.s, bge.un
                case 0x35: case 0x42: // bgt.un.s, bgt.un
                case 0x36: case 0x43: // ble.un.s, ble.un
                case 0x37: case 0x44: // blt.un.s, blt.un
                    visit(pc + 1);
                    visit(ins.target);
                    break;
                default:
                    throw metadata::ParseError{5, 0, "unsupported opcode in SortedList IL"};
                }
            }
            require(saw_term, "SortedList body has no reachable terminator");
        }
    };

    // Execute any bound body in `this` VariantPlan!
    struct Runner {
        const VariantPlan& plan;
        LinkedSortedList::Runtime& rt;
        uint32_t sl_id = 0;       // owning SortedList handle (in IntLists or RefSortedLists)
        uint32_t view_id = 0;     // KeyList/ValueList handle (when invoked on view)
        const interp::Options& options;
        interp::Result& result;
        LinkedSortedList::Trace* trace;
        // Temporary newly-allocated buffers for set_Capacity (newKeys / newValues locals)
        std::vector<int32_t> tmp_int_keys;
        std::vector<int32_t> tmp_int_vals;
        uint32_t tmp_ref_keys = 0;
        uint32_t tmp_ref_vals = 0;
        // CopyTo destination array ID (Storage int[] or StringPool string[])
        uint32_t dest_arr_id = 0;

        void emit(const Image* cimg, const Method& caller, const Instruction& site,
                  const Image* timg, const Method& callee, const char* ev) {
            if (trace) trace->push(cimg, &caller, &site, timg, &callee, ev);
        }

        void fail(int32_t status, const Image* img, const Method& m, uint32_t il, const char* reason) {
            result.status = status;
            result.image = img;
            result.method = &m;
            result.il_offset = il;
            result.reason = reason;
        }

        // Array helpers abstracting IntLists (IntInt) vs RefSortedLists (IntString / StringInt)
        uint32_t current_count() const {
            if (plan.variant == SortedListVariant::IntInt) return rt.int_lists.sorted_int_storage(sl_id).count;
            return rt.ref_lists.entry(sl_id).count;
        }
        void set_count(uint32_t n) {
            if (plan.variant == SortedListVariant::IntInt) rt.int_lists.sorted_int_storage(sl_id).count = n;
            else rt.ref_lists.entry(sl_id).count = n;
        }
        uint32_t current_version() const {
            if (plan.variant == SortedListVariant::IntInt) return rt.int_lists.sorted_int_storage(sl_id).version;
            return rt.ref_lists.entry(sl_id).version;
        }
        void set_version(uint32_t v) {
            if (plan.variant == SortedListVariant::IntInt) rt.int_lists.sorted_int_storage(sl_id).version = v;
            else rt.ref_lists.entry(sl_id).version = v;
        }
        uint32_t key_len(bool is_tmp) const {
            if (plan.variant == SortedListVariant::IntInt)
                return static_cast<uint32_t>((is_tmp ? tmp_int_keys : rt.int_lists.sorted_int_storage(sl_id).keys).size());
            if (!plan.key_is_str())
                return static_cast<uint32_t>((is_tmp ? tmp_int_keys : rt.ref_lists.entry(sl_id).ints).size());
            const uint32_t rid = is_tmp ? tmp_ref_keys : rt.ref_lists.entry(sl_id).refs;
            return rid ? static_cast<uint32_t>(rt.storage.length(rid)) : 0u;
        }
        uint32_t val_len(bool is_tmp) const {
            if (plan.variant == SortedListVariant::IntInt)
                return static_cast<uint32_t>((is_tmp ? tmp_int_vals : rt.int_lists.sorted_int_storage(sl_id).values).size());
            if (!plan.val_is_str())
                return static_cast<uint32_t>((is_tmp ? tmp_int_vals : rt.ref_lists.entry(sl_id).ints).size());
            const uint32_t rid = is_tmp ? tmp_ref_vals : rt.ref_lists.entry(sl_id).refs;
            return rid ? static_cast<uint32_t>(rt.storage.length(rid)) : 0u;
        }
        uint32_t read_key(bool is_tmp, uint32_t idx) const {
            if (plan.variant == SortedListVariant::IntInt) {
                const auto& v = is_tmp ? tmp_int_keys : rt.int_lists.sorted_int_storage(sl_id).keys;
                return static_cast<uint32_t>(v.at(idx));
            }
            if (!plan.key_is_str()) {
                const auto& v = is_tmp ? tmp_int_keys : rt.ref_lists.entry(sl_id).ints;
                return static_cast<uint32_t>(v.at(idx));
            }
            const uint32_t rid = is_tmp ? tmp_ref_keys : rt.ref_lists.entry(sl_id).refs;
            return static_cast<uint32_t>(rt.storage.object_element(rid, static_cast<int32_t>(idx)).bits);
        }
        void write_key(bool is_tmp, uint32_t idx, uint32_t bits) {
            if (plan.variant == SortedListVariant::IntInt) {
                auto& v = is_tmp ? tmp_int_keys : rt.int_lists.sorted_int_storage(sl_id).keys;
                v.at(idx) = interp::signed_bits(bits);
                return;
            }
            if (!plan.key_is_str()) {
                auto& v = is_tmp ? tmp_int_keys : rt.ref_lists.entry(sl_id).ints;
                v.at(idx) = interp::signed_bits(bits);
                return;
            }
            const uint32_t rid = is_tmp ? tmp_ref_keys : rt.ref_lists.entry(sl_id).refs;
            rt.storage.set_object_element(rid, static_cast<int32_t>(idx), {bits, bits ? Kind::String : Kind::Null});
        }
        uint32_t read_val(bool is_tmp, uint32_t idx) const {
            if (plan.variant == SortedListVariant::IntInt) {
                const auto& v = is_tmp ? tmp_int_vals : rt.int_lists.sorted_int_storage(sl_id).values;
                return static_cast<uint32_t>(v.at(idx));
            }
            if (!plan.val_is_str()) {
                const auto& v = is_tmp ? tmp_int_vals : rt.ref_lists.entry(sl_id).ints;
                return static_cast<uint32_t>(v.at(idx));
            }
            const uint32_t rid = is_tmp ? tmp_ref_vals : rt.ref_lists.entry(sl_id).refs;
            return static_cast<uint32_t>(rt.storage.object_element(rid, static_cast<int32_t>(idx)).bits);
        }
        void write_val(bool is_tmp, uint32_t idx, uint32_t bits) {
            if (plan.variant == SortedListVariant::IntInt) {
                auto& v = is_tmp ? tmp_int_vals : rt.int_lists.sorted_int_storage(sl_id).values;
                v.at(idx) = interp::signed_bits(bits);
                return;
            }
            if (!plan.val_is_str()) {
                auto& v = is_tmp ? tmp_int_vals : rt.ref_lists.entry(sl_id).ints;
                v.at(idx) = interp::signed_bits(bits);
                return;
            }
            const uint32_t rid = is_tmp ? tmp_ref_vals : rt.ref_lists.entry(sl_id).refs;
            rt.storage.set_object_element(rid, static_cast<int32_t>(idx), {bits, bits ? Kind::String : Kind::Null});
        }

        void alloc_tmp_array(bool is_keys, uint32_t cap) {
            if (cap > RefSortedLists::item_limit) throw StorageError{7, "sorted list array capacity limit"};
            const bool is_str = is_keys ? plan.key_is_str() : plan.val_is_str();
            if (!is_str) {
                auto& dst = is_keys ? tmp_int_keys : tmp_int_vals;
                dst.assign(cap, 0);
            } else {
                const uint32_t rid = rt.storage.object_array(static_cast<int32_t>(cap));
                if (is_keys) tmp_ref_keys = rid;
                else tmp_ref_vals = rid;
            }
        }

        void commit_keys_array(bool from_tmp) {
            if (!from_tmp) return;
            if (plan.variant == SortedListVariant::IntInt) {
                auto st = rt.int_lists.sorted_int_storage(sl_id);
                const auto old_cap = st.capacity;
                const auto new_cap = static_cast<uint32_t>(tmp_int_keys.size());
                if (new_cap > old_cap && new_cap - old_cap > st.item_limit - st.allocated)
                    throw StorageError{7, "sorted list capacity limit"};
                st.allocated = st.allocated - old_cap + new_cap;
                st.keys.swap(tmp_int_keys);
                tmp_int_keys.clear();
                st.capacity = new_cap;
                return;
            }
            auto& e = rt.ref_lists.entry(sl_id);
            const auto old_cap = e.capacity;
            if (!plan.key_is_str()) {
                const auto new_cap = static_cast<uint32_t>(tmp_int_keys.size());
                rt.ref_lists.account_capacity(old_cap, new_cap);
                e.ints.swap(tmp_int_keys);
                tmp_int_keys.clear();
                e.capacity = new_cap;
            } else {
                const auto new_cap = tmp_ref_keys ? static_cast<uint32_t>(rt.storage.length(tmp_ref_keys)) : 0u;
                rt.ref_lists.account_capacity(old_cap, new_cap);
                e.refs = tmp_ref_keys;
                tmp_ref_keys = 0;
                e.capacity = new_cap;
            }
        }

        void commit_vals_array(bool from_tmp) {
            if (!from_tmp) return;
            if (plan.variant == SortedListVariant::IntInt) {
                auto st = rt.int_lists.sorted_int_storage(sl_id);
                st.values.swap(tmp_int_vals);
                tmp_int_vals.clear();
                return;
            }
            auto& e = rt.ref_lists.entry(sl_id);
            if (!plan.val_is_str()) {
                e.ints.swap(tmp_int_vals);
                tmp_int_vals.clear();
            } else {
                e.refs = tmp_ref_vals;
                tmp_ref_vals = 0;
            }
        }

        void forward_move_trace(const Method& outer_caller, const LinkedListItem::Trace& sub) {
            if (!trace) return;
            for (size_t i = 0; i < sub.used; ++i) {
                const auto& ev = i < sub.events.size() ? sub.events[i] : sub.extra[i - sub.events.size()];
                const Image* cimg = (ev.caller == &outer_caller) ? plan.col_image : plan.core_image;
                trace->push(cimg, ev.caller, ev.site, plan.core_image, ev.callee, ev.event);
            }
        }

        void run_array_copy(const Method& caller, const Instruction& site, uint32_t depth,
                            const LinkedListItem::ArrayMove& mv, bool is_str, bool is_prefix,
                            bool src_is_keys, bool src_tmp, uint32_t src_idx,
                            bool dst_is_keys, bool dst_tmp, uint32_t dst_idx, uint32_t count,
                            bool to_caller_dest) {
            using Move = LinkedListItem::ArrayMove;
            LinkedListItem::Trace sub;
            LinkedListItem::Trace* sub_ptr = trace ? &sub : nullptr;
            if (!is_str) {
                std::vector<int32_t>* svec = nullptr;
                std::vector<int32_t>* dvec = nullptr;
                std::vector<int32_t> dest_scratch;
                if (plan.variant == SortedListVariant::IntInt) {
                    auto st = rt.int_lists.sorted_int_storage(sl_id);
                    svec = src_is_keys ? (src_tmp ? &tmp_int_keys : &st.keys)
                                       : (src_tmp ? &tmp_int_vals : &st.values);
                    if (!to_caller_dest)
                        dvec = dst_is_keys ? (dst_tmp ? &tmp_int_keys : &st.keys)
                                           : (dst_tmp ? &tmp_int_vals : &st.values);
                } else {
                    auto& e = rt.ref_lists.entry(sl_id);
                    svec = src_tmp ? (src_is_keys ? &tmp_int_keys : &tmp_int_vals) : &e.ints;
                    if (!to_caller_dest)
                        dvec = dst_tmp ? (dst_is_keys ? &tmp_int_keys : &tmp_int_vals) : &e.ints;
                }
                if (to_caller_dest) {
                    if (!dest_arr_id) {
                        rt.exception = {"System.ArgumentNullException", u"destinationArray",
                                        u"Value cannot be null.", false, 0, true};
                        fail(6, plan.col_image, caller, site.il, "System.ArgumentNullException");
                        return;
                    }
                    const auto dlen = rt.storage.length(dest_arr_id);
                    if (static_cast<int32_t>(dst_idx) < 0) {
                        rt.exception = {"System.ArgumentOutOfRangeException", u"destinationIndex",
                                        u"Non-negative number required.", true, static_cast<int32_t>(dst_idx), false};
                        fail(6, plan.col_image, caller, site.il, "System.ArgumentOutOfRangeException");
                        return;
                    }
                    if (count > static_cast<uint32_t>(dlen) - dst_idx || dst_idx > static_cast<uint32_t>(dlen)) {
                        rt.exception = {"System.ArgumentException", u"",
                                        u"Destination array was not long enough.", false, 0, false};
                        fail(6, plan.col_image, caller, site.il, "System.ArgumentException");
                        return;
                    }
                    dest_scratch.resize(static_cast<size_t>(dlen), 0);
                    dvec = &dest_scratch;
                }
                Move::Endpoint sep{};
                sep.fresh = svec;
                sep.stride = sizeof(int32_t);
                Move::Endpoint dep{};
                dep.fresh = dvec;
                dep.stride = sizeof(int32_t);
                Move::Execution ex{mv, nullptr, nullptr, sep, dep, result, options, sub_ptr};
                ex.references = false;
                ex.start(caller, site, src_idx, dst_idx, count, depth, is_prefix ? Move::Prefix : Move::Copy);
                forward_move_trace(caller, sub);
                if (!result.status && to_caller_dest) {
                    for (uint32_t i = 0; i < count; ++i)
                        rt.storage.set_element(dest_arr_id, static_cast<int32_t>(dst_idx + i),
                                               dest_scratch[dst_idx + i]);
                }
                return;
            }

            // Reference array (string[]) via Storage::object_array + BulkMoveWithWriteBarrier!
            auto& e = rt.ref_lists.entry(sl_id);
            const uint32_t srid = src_tmp ? (src_is_keys ? tmp_ref_keys : tmp_ref_vals) : e.refs;
            uint32_t drid = 0;
            if (to_caller_dest) {
                if (!dest_arr_id) {
                    rt.exception = {"System.ArgumentNullException", u"destinationArray",
                                    u"Value cannot be null.", false, 0, true};
                    fail(6, plan.col_image, caller, site.il, "System.ArgumentNullException");
                    return;
                }
                const auto dlen = rt.strings.array_length(dest_arr_id);
                if (static_cast<int32_t>(dst_idx) < 0) {
                    rt.exception = {"System.ArgumentOutOfRangeException", u"destinationIndex",
                                    u"Non-negative number required.", true, static_cast<int32_t>(dst_idx), false};
                    fail(6, plan.col_image, caller, site.il, "System.ArgumentOutOfRangeException");
                    return;
                }
                if (dst_idx > static_cast<uint32_t>(dlen) || count > static_cast<uint32_t>(dlen) - dst_idx) {
                    rt.exception = {"System.ArgumentException", u"",
                                    u"Destination array was not long enough.", false, 0, false};
                    fail(6, plan.col_image, caller, site.il, "System.ArgumentException");
                    return;
                }
                drid = rt.storage.object_array(dlen);
            } else {
                drid = dst_tmp ? (dst_is_keys ? tmp_ref_keys : tmp_ref_vals) : e.refs;
            }
            Move::Endpoint sep{};
            sep.id = srid;
            sep.objects = &rt.storage;
            sep.stride = sizeof(gc::RefSlot);
            Move::Endpoint dep{};
            dep.id = drid;
            dep.objects = &rt.storage;
            dep.stride = sizeof(gc::RefSlot);
            Move::Execution ex{mv, nullptr, nullptr, sep, dep, result, options, sub_ptr};
            ex.references = true;
            ex.start(caller, site, src_idx, dst_idx, count, depth, is_prefix ? Move::Prefix : Move::Copy);
            forward_move_trace(caller, sub);
            if (!result.status && to_caller_dest) {
                for (uint32_t i = 0; i < count; ++i) {
                    const auto elem = rt.storage.object_element(drid, static_cast<int32_t>(dst_idx + i));
                    rt.strings.set_element(dest_arr_id, static_cast<int32_t>(dst_idx + i),
                                           static_cast<uint32_t>(elem.bits));
                }
            }
        }

        void run_array_clear_ref(const Method& caller, const Instruction& site, uint32_t depth,
                                 const LinkedListItem::ArrayMove& mv, uint32_t start, uint32_t count) {
            using Move = LinkedListItem::ArrayMove;
            auto& e = rt.ref_lists.entry(sl_id);
            if (!e.refs) e.refs = rt.storage.object_array(0);
            Move::Endpoint ep{};
            ep.id = e.refs;
            ep.objects = &rt.storage;
            ep.stride = sizeof(gc::RefSlot);
            LinkedListItem::Trace sub;
            LinkedListItem::Trace* sub_ptr = trace ? &sub : nullptr;
            Move::Execution ex{mv, nullptr, nullptr, ep, ep, result, options, sub_ptr};
            ex.references = true;
            ex.first = ex.last = static_cast<uintptr_t>(start) * sizeof(gc::RefSlot);
            ex.length = static_cast<uintptr_t>(count) * sizeof(gc::RefSlot);
            const Move::Args cargs{{{Move::Tag::Array}, {Move::Tag::Dst, start}, {Move::Tag::Count, count}}};
            ex.call(caller, site, Move::ClearRange, depth, cargs);
            forward_move_trace(caller, sub);
        }

        SlotVal call_body(const Image* caller_img, const Method& caller, const Instruction& site,
                          BodyId callee_id, const std::array<SlotVal, 6>& args, uint32_t depth) {
            const auto& tb = plan.bodies[callee_id];
            const auto& callee = *tb.fn.method;
            if (depth >= options.max_depth) {
                fail(7, caller_img, caller, site.il, "SortedList call depth");
                return {};
            }
            const ir::Instruction call_ins{ir::Op::Call, site.il, 0, 0, callee.parameter_count, callee_id, site.operand};
            if (options.on_safepoint) options.on_safepoint(options.user, caller, call_ins, depth);
            if (options.on_call) options.on_call(options.user, caller, call_ins, callee);
            emit(caller_img, caller, site, tb.fn.origin, callee, "enter");
            if (options.on_enter) options.on_enter(options.user, callee, depth + 1);
            const auto out = run_body(callee_id, args, depth + 1);
            if (!result.status || result.status == 6)
                emit(caller_img, caller, site, tb.fn.origin, callee, result.status ? "unwind" : "return");
            return out;
        }

        SlotVal run_body(BodyId id, std::array<SlotVal, 6> args, uint32_t depth) {
            const auto& b = plan.bodies[id];
            const auto& m = *b.fn.method;
            const auto* img = b.fn.origin;
            const auto& code = b.fn.code;

            std::array<SlotVal, sl_stack_limit> stack{};
            std::array<SlotVal, sl_max_locals> locals{};
            size_t top = 0;

            const auto push = [&](SlotVal v) {
                require(top < sl_stack_limit && v.tag != ValTag::Empty, "SortedList stack overflow");
                stack[top++] = std::move(v);
            };
            const auto pop = [&]() -> SlotVal {
                require(top, "SortedList empty stack");
                auto v = std::move(stack[--top]);
                stack[top] = {};
                return v;
            };
            const auto as_i32 = [](const SlotVal& v) -> int32_t {
                return static_cast<int32_t>(static_cast<uint32_t>(v.bits));
            };
            const auto as_truth = [](const SlotVal& v) -> bool {
                if (v.tag == ValTag::BoxedI32) return true;
                if (v.tag == ValTag::KeyArr || v.tag == ValTag::ValArr || v.tag == ValTag::DestArr) return true;
                if (v.tag == ValTag::Receiver || v.tag == ValTag::ViewReceiver) return v.bits != 0;
                if (v.tag == ValTag::String || v.tag == ValTag::BoxedStr) return v.bits != 0;
                if (v.tag == ValTag::Comparer || v.tag == ValTag::ResMgr) return v.bits != 0;
                return v.bits != 0;
            };

            size_t pc = 0;
            while (pc < code.size()) {
                const auto& ins = code[pc];
                if (result.steps >= options.budget) {
                    fail(7, img, m, ins.il, "SortedList instruction budget");
                    return {};
                }
                ++result.steps;
                const auto op = ins.op;
                size_t next_pc = pc + 1;

                switch (op) {
                case 0x00: break;
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                    push(args.at(ins.operand));
                    break;
                case 0x0f: // ldarga.s (used in get_Item for constrained key.ToString())
                    require(id == SlGetItem && ins.operand == 1, "unexpected ldarga");
                    push({ValTag::ArgKeyAddr, args[1].bits});
                    break;
                case 0x10: // starg.s
                    args.at(ins.operand) = pop();
                    break;
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                    push(locals.at(ins.operand));
                    break;
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                    locals.at(ins.operand) = pop();
                    break;
                case 0x12: // ldloca.s
                    push({ValTag::LocalAddr, ins.operand});
                    break;
                case 0x14: push({ValTag::String, 0}); break; // ldnull
                case 0x15: push({ValTag::I32, static_cast<uint32_t>(-1)}); break;
                case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
                case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                    push({ValTag::I32, static_cast<uint32_t>(ins.operand)});
                    break;
                case 0x23: // ldc.r8
                    push({ValTag::F64, ins.wide});
                    break;
                case 0x25: // dup
                    require(top, "SortedList dup underflow");
                    push(stack[top - 1]);
                    break;
                case 0x26: // pop
                    (void)pop();
                    break;
                case 0x4a: { // ldind.i4
                    const auto addr = pop();
                    require(addr.tag == ValTag::ArgKeyAddr || addr.tag == ValTag::ElemKeyAddr, "invalid ldind.i4");
                    push({ValTag::I32, addr.bits});
                    break;
                }
                case 0x58: { // add
                    const auto r = pop();
                    const auto l = pop();
                    push({ValTag::I32, static_cast<uint32_t>(as_i32(l) + as_i32(r))});
                    break;
                }
                case 0x59: { // sub
                    const auto r = pop();
                    const auto l = pop();
                    push({ValTag::I32, static_cast<uint32_t>(as_i32(l) - as_i32(r))});
                    break;
                }
                case 0x5a: { // mul
                    const auto r = pop();
                    const auto l = pop();
                    if (l.tag == ValTag::F64 || r.tag == ValTag::F64) {
                        double a = 0.0, d = 0.0;
                        std::memcpy(&a, &l.bits, sizeof(a));
                        std::memcpy(&d, &r.bits, sizeof(d));
                        const double prod = a * d;
                        uint64_t out_bits = 0;
                        std::memcpy(&out_bits, &prod, sizeof(out_bits));
                        push({ValTag::F64, out_bits});
                    } else {
                        push({ValTag::I32, static_cast<uint32_t>(as_i32(l) * as_i32(r))});
                    }
                    break;
                }
                case 0x63: { // shr (arithmetic right shift)
                    const auto r = pop();
                    const auto l = pop();
                    push({ValTag::I32, static_cast<uint32_t>(as_i32(l) >> (r.bits & 31u))});
                    break;
                }
                case 0x66: { // not
                    const auto v = pop();
                    const uint32_t inverted = ~static_cast<uint32_t>(v.bits);
                    push({ValTag::I32, inverted});
                    break;
                }
                case 0x69: { // conv.i4
                    const auto v = pop();
                    if (v.tag == ValTag::F64) {
                        double d = 0.0;
                        std::memcpy(&d, &v.bits, sizeof(d));
                        push({ValTag::I32, static_cast<uint32_t>(static_cast<int32_t>(d))});
                    } else {
                        push({ValTag::I32, static_cast<uint32_t>(v.bits)});
                    }
                    break;
                }
                case 0x6a: { // conv.i8
                    const auto v = pop();
                    push({ValTag::I64, static_cast<uint64_t>(static_cast<int64_t>(as_i32(v)))});
                    break;
                }
                case 0x6c: { // conv.r8
                    const auto v = pop();
                    const double d = static_cast<double>(as_i32(v));
                    uint64_t out_bits = 0;
                    std::memcpy(&out_bits, &d, sizeof(out_bits));
                    push({ValTag::F64, out_bits});
                    break;
                }
                case 0x6e: { // conv.u8
                    const auto v = pop();
                    push({ValTag::I64, static_cast<uint64_t>(static_cast<uint32_t>(v.bits))});
                    break;
                }
                case 0x72: { // ldstr
                    SlotVal sv{ValTag::String, 1};
                    sv.text = b.literals.at(pc);
                    push(std::move(sv));
                    break;
                }
                case 0xd0: // ldtoken
                    push({ValTag::TypeHandle, ins.operand});
                    break;
                case 0x8c: { // box
                    const auto v = pop();
                    if (v.tag == ValTag::I32) push({ValTag::BoxedI32, v.bits});
                    else if (v.tag == ValTag::String) {
                        SlotVal bsv{ValTag::BoxedStr, v.bits};
                        bsv.text = v.text;
                        push(std::move(bsv));
                    } else push(v);
                    break;
                }
                case 0x8d: { // newarr
                    const auto len = as_i32(pop());
                    require(len >= 0, "negative SortedList array allocation");
                    const bool is_keys = (id == SlCtorCap) ? (ins.il < 0x1D) : (ins.il < 0x38);
                    alloc_tmp_array(is_keys, static_cast<uint32_t>(len));
                    push({is_keys ? ValTag::KeyArr : ValTag::ValArr, 1});
                    break;
                }
                case 0x8e: { // ldlen
                    const auto arr = pop();
                    uint32_t len = 0;
                    if (arr.tag == ValTag::KeyArr) len = key_len(arr.bits != 0);
                    else if (arr.tag == ValTag::ValArr) len = val_len(arr.bits != 0);
                    else throw StorageError{3, "invalid ldlen target"};
                    push({ValTag::I32, len});
                    break;
                }
                case 0x8f: { // ldelema (GenericArraySortHelper.BinarySearch 4-arg)
                    const auto idx = static_cast<uint32_t>(pop().bits);
                    const auto arr = pop();
                    require(arr.tag == ValTag::KeyArr, "invalid ldelema target");
                    push({ValTag::ElemKeyAddr, read_key(arr.bits != 0, idx)});
                    break;
                }
                case 0xa3: { // ldelem
                    const auto idx = static_cast<uint32_t>(pop().bits);
                    const auto arr = pop();
                    if (arr.tag == ValTag::KeyArr) {
                        const auto val = read_key(arr.bits != 0, idx);
                        push({plan.key_is_str() ? ValTag::String : ValTag::I32, val});
                    } else if (arr.tag == ValTag::ValArr) {
                        const auto val = read_val(arr.bits != 0, idx);
                        push({plan.val_is_str() ? ValTag::String : ValTag::I32, val});
                    } else throw StorageError{3, "invalid ldelem target"};
                    break;
                }
                case 0xa4: { // stelem
                    const auto val = pop();
                    const auto idx = static_cast<uint32_t>(pop().bits);
                    const auto arr = pop();
                    if (arr.tag == ValTag::KeyArr) write_key(arr.bits != 0, idx, static_cast<uint32_t>(val.bits));
                    else if (arr.tag == ValTag::ValArr) write_val(arr.bits != 0, idx, static_cast<uint32_t>(val.bits));
                    else throw StorageError{3, "invalid stelem target"};
                    break;
                }
                case 0x81: { // stobj (TryGetValue out value)
                    const auto val = pop();
                    const auto dst = pop();
                    require(dst.tag == ValTag::OutRef, "unexpected stobj");
                    rt.out_bits = static_cast<uint32_t>(val.bits);
                    rt.out_kind = plan.val_is_str() ? Kind::String : Kind::I32;
                    rt.has_out = true;
                    break;
                }
                case 0xfe15: { // initobj
                    const auto dst = pop();
                    if (dst.tag == ValTag::OutRef) {
                        rt.out_bits = 0;
                        rt.out_kind = plan.val_is_str() ? Kind::String : Kind::I32;
                        rt.has_out = true;
                    } else if (dst.tag == ValTag::LocalAddr) {
                        const bool is_str = (dst.bits == 0) ? plan.key_is_str() : plan.val_is_str();
                        locals.at(static_cast<size_t>(dst.bits)) = {is_str ? ValTag::String : ValTag::I32, 0};
                    } else throw StorageError{3, "unexpected initobj"};
                    break;
                }
                case 0xfe01: { // ceq
                    const auto r = pop();
                    const auto l = pop();
                    push({ValTag::I32, l.bits == r.bits ? 1u : 0u});
                    break;
                }
                case 0xfe02: { // cgt
                    const auto r = pop();
                    const auto l = pop();
                    push({ValTag::I32, as_i32(l) > as_i32(r) ? 1u : 0u});
                    break;
                }
                case 0xfe04: { // clt
                    const auto r = pop();
                    const auto l = pop();
                    push({ValTag::I32, as_i32(l) < as_i32(r) ? 1u : 0u});
                    break;
                }
                case 0x7b: case 0x7e: { // ldfld, ldsfld
                    const auto& e = b.edges[pc];
                    if (op == 0x7b) (void)pop();
                    switch (e.kind) {
                    case EdgeKind::FieldKeys: push({ValTag::KeyArr, 0}); break;
                    case EdgeKind::FieldValues: push({ValTag::ValArr, 0}); break;
                    case EdgeKind::FieldSize: push({ValTag::I32, current_count()}); break;
                    case EdgeKind::FieldVersion: push({ValTag::I32, current_version()}); break;
                    case EdgeKind::FieldComparer: push({ValTag::Comparer, 1}); break;
                    case EdgeKind::FieldKeyList:
                        push({ValTag::ViewReceiver, rt.ref_lists.get_cached_view(plan.variant, sl_id, false)});
                        break;
                    case EdgeKind::FieldValueList:
                        push({ValTag::ViewReceiver, rt.ref_lists.get_cached_view(plan.variant, sl_id, true)});
                        break;
                    case EdgeKind::FieldKeyListDict:
                    case EdgeKind::FieldValueListDict:
                        push({ValTag::Receiver, sl_id});
                        break;
                    case EdgeKind::FieldSrUsingKeys:
                    case EdgeKind::FieldCoreSrUsingKeys:
                        push({ValTag::I32, 0});
                        break;
                    case EdgeKind::FieldSrResourceManager:
                        push({ValTag::ResMgr, 0});
                        break;
                    case EdgeKind::FieldCoreEmptyArray:
                        alloc_tmp_array(id == CoreArrEmptyKey, 0);
                        push({id == CoreArrEmptyKey ? ValTag::KeyArr : ValTag::ValArr, 1});
                        break;
                    case EdgeKind::FieldCoreSortHelper:
                        push({ValTag::SortHelper, 1});
                        break;
                    case EdgeKind::FieldCoreComparerDefault:
                        push({ValTag::Comparer, 1});
                        break;
                    case EdgeKind::FieldCoreEqCompDefault:
                        push({ValTag::EqComparer, 1});
                        break;
                    default: throw StorageError{3, "invalid SortedList field load"};
                    }
                    break;
                }
                case 0x7d: case 0x80: { // stfld, stsfld
                    const auto& e = b.edges[pc];
                    const auto val = pop();
                    if (op == 0x7d) (void)pop();
                    switch (e.kind) {
                    case EdgeKind::FieldKeys: commit_keys_array(val.bits != 0); break;
                    case EdgeKind::FieldValues: commit_vals_array(val.bits != 0); break;
                    case EdgeKind::FieldSize: set_count(static_cast<uint32_t>(val.bits)); break;
                    case EdgeKind::FieldVersion: set_version(static_cast<uint32_t>(val.bits)); break;
                    case EdgeKind::FieldComparer:
                        require(val.bits == 1, "unsupported non-default SortedList comparer");
                        break;
                    case EdgeKind::FieldKeyList:
                        rt.ref_lists.set_cached_view(plan.variant, sl_id, false, static_cast<uint32_t>(val.bits));
                        break;
                    case EdgeKind::FieldValueList:
                        rt.ref_lists.set_cached_view(plan.variant, sl_id, true, static_cast<uint32_t>(val.bits));
                        break;
                    case EdgeKind::FieldKeyListDict:
                    case EdgeKind::FieldValueListDict:
                    case EdgeKind::FieldSrResourceManager:
                        break;
                    default: throw StorageError{3, "invalid SortedList field store"};
                    }
                    break;
                }
                case 0x2b: case 0x38: case 0xde:
                    next_pc = ins.target;
                    break;
                case 0x2c: case 0x39:
                    if (!as_truth(pop())) next_pc = ins.target;
                    break;
                case 0x2d: case 0x3a:
                    if (as_truth(pop())) next_pc = ins.target;
                    break;
                case 0x2e: case 0x3b: case 0x2f: case 0x3c: case 0x30: case 0x3d:
                case 0x31: case 0x3e: case 0x32: case 0x3f: case 0x33: case 0x40:
                case 0x34: case 0x41: case 0x35: case 0x42: case 0x36: case 0x43:
                case 0x37: case 0x44: {
                    const auto r = pop();
                    const auto l = pop();
                    bool take = false;
                    if (l.tag == ValTag::I64 || r.tag == ValTag::I64) {
                        const auto a = static_cast<int64_t>(l.bits);
                        const auto c = static_cast<int64_t>(r.bits);
                        const auto ua = l.bits;
                        const auto uc = r.bits;
                        switch (op) {
                        case 0x2e: case 0x3b: take = a == c; break;
                        case 0x2f: case 0x3c: take = a >= c; break;
                        case 0x30: case 0x3d: take = a > c; break;
                        case 0x31: case 0x3e: take = a <= c; break;
                        case 0x32: case 0x3f: take = a < c; break;
                        case 0x33: case 0x40: take = ua != uc; break;
                        case 0x34: case 0x41: take = ua >= uc; break;
                        case 0x35: case 0x42: take = ua > uc; break;
                        case 0x36: case 0x43: take = ua <= uc; break;
                        case 0x37: case 0x44: take = ua < uc; break;
                        default: break;
                        }
                    } else {
                        const auto a = as_i32(l);
                        const auto c = as_i32(r);
                        const auto ua = static_cast<uint32_t>(l.bits);
                        const auto uc = static_cast<uint32_t>(r.bits);
                        switch (op) {
                        case 0x2e: case 0x3b: take = ua == uc; break;
                        case 0x2f: case 0x3c: take = a >= c; break;
                        case 0x30: case 0x3d: take = a > c; break;
                        case 0x31: case 0x3e: take = a <= c; break;
                        case 0x32: case 0x3f: take = a < c; break;
                        case 0x33: case 0x40: take = ua != uc; break;
                        case 0x34: case 0x41: take = ua >= uc; break;
                        case 0x35: case 0x42: take = ua > uc; break;
                        case 0x36: case 0x43: take = ua <= uc; break;
                        case 0x37: case 0x44: take = ua < uc; break;
                        default: break;
                        }
                    }
                    if (take) next_pc = ins.target;
                    break;
                }
                case 0x28: case 0x6f: case 0x73: {
                    const auto& e = b.edges[pc];
                    if (e.kind == EdgeKind::CallBody) {
                        const auto& target_m = *e.target_method;
                        const bool is_inst = (target_m.calling_convention & 0x20u) != 0u;
                        const size_t n = target_m.parameter_count + (is_inst ? 1u : 0u);
                        std::array<SlotVal, 6> cargs{};
                        for (size_t i = n; i > 0; --i) cargs[i - 1] = pop();
                        // Special case: constrained String.CompareTo receives ElemKeyAddr; dereference to String.
                        if (e.callee == CoreStringCompareTo && cargs[0].tag == ValTag::ElemKeyAddr)
                            cargs[0].tag = ValTag::String;
                        if (e.callee == CoreStrToStr && cargs[0].tag == ValTag::ArgKeyAddr)
                            cargs[0].tag = ValTag::String;
                        const auto ret = call_body(img, m, ins, e.callee, cargs, depth);
                        if (result.status) return {};
                        if (ret.tag != ValTag::Empty) push(ret);
                        break;
                    }
                    if (e.kind == EdgeKind::NewKeyList || e.kind == EdgeKind::NewValueList) {
                        const auto dict = pop();
                        const bool is_val = (e.kind == EdgeKind::NewValueList);
                        const auto vid = rt.ref_lists.create_view(plan.variant, sl_id, is_val);
                        std::array<SlotVal, 6> cargs{};
                        cargs[0] = {ValTag::ViewReceiver, vid};
                        cargs[1] = dict;
                        (void)call_body(img, m, ins, e.callee, cargs, depth);
                        if (result.status) return {};
                        push({ValTag::ViewReceiver, vid});
                        break;
                    }
                    if (e.kind == EdgeKind::SvcArrCopy3Key || e.kind == EdgeKind::SvcArrCopy3Val) {
                        const auto cnt = static_cast<uint32_t>(pop().bits);
                        const auto dst = pop();
                        const auto src = pop();
                        const bool is_k = (e.kind == EdgeKind::SvcArrCopy3Key);
                        const auto& mv = is_k ? *plan.copy3_key : *plan.copy3_val;
                        run_array_copy(m, ins, depth, mv, is_k ? plan.key_is_str() : plan.val_is_str(),
                                       true, is_k, src.bits != 0, 0, is_k, dst.bits != 0, 0, cnt, false);
                        if (result.status) return {};
                        break;
                    }
                    if (e.kind == EdgeKind::SvcArrCopy5Key || e.kind == EdgeKind::SvcArrCopy5Val ||
                        e.kind == EdgeKind::SvcArrCopy5KeyToDest || e.kind == EdgeKind::SvcArrCopy5ValToDest) {
                        const auto cnt = static_cast<uint32_t>(pop().bits);
                        const auto didx = static_cast<uint32_t>(pop().bits);
                        const auto dst = pop();
                        const auto sidx = static_cast<uint32_t>(pop().bits);
                        const auto src = pop();
                        const bool is_k = (e.kind == EdgeKind::SvcArrCopy5Key || e.kind == EdgeKind::SvcArrCopy5KeyToDest);
                        const bool to_dest = (e.kind == EdgeKind::SvcArrCopy5KeyToDest || e.kind == EdgeKind::SvcArrCopy5ValToDest);
                        const auto& mv = is_k ? *plan.copy5_key : *plan.copy5_val;
                        run_array_copy(m, ins, depth, mv, is_k ? plan.key_is_str() : plan.val_is_str(),
                                       false, is_k, src.bits != 0, sidx, is_k, dst.bits != 0, didx, cnt, to_dest);
                        if (result.status) return {};
                        break;
                    }
                    if (e.kind == EdgeKind::SvcArrClearKey || e.kind == EdgeKind::SvcArrClearVal) {
                        const auto cnt = static_cast<uint32_t>(pop().bits);
                        const auto idx = static_cast<uint32_t>(pop().bits);
                        (void)pop();
                        const bool is_k = (e.kind == EdgeKind::SvcArrClearKey);
                        const auto& mv = is_k ? *plan.clear_key : *plan.clear_val;
                        run_array_clear_ref(m, ins, depth, mv, idx, cnt);
                        if (result.status) return {};
                        break;
                    }
                    if (e.kind == EdgeKind::SvcArrIndexOfInt) {
                        const auto cnt = as_i32(pop());
                        const auto start = as_i32(pop());
                        const auto needle = as_i32(pop());
                        (void)pop(); // values array
                        const auto& vec = (plan.variant == SortedListVariant::IntInt)
                            ? rt.int_lists.sorted_int_storage(sl_id).values
                            : rt.ref_lists.entry(sl_id).ints;
                        emit(img, m, ins, plan.core_image, *e.target_method, "enter");
                        LinkedListItem::Trace sub;
                        LinkedListItem::Trace* sub_ptr = trace ? &sub : nullptr;
                        auto sub_opt = options;
                        sub_opt.budget = options.budget - result.steps;
                        const auto res = plan.index_of_int->execute_raw_int_search(
                            vec, needle, start, cnt, sub_opt, sub_ptr, depth + 1);
                        result.steps += res.steps;
                        if (trace) {
                            for (size_t i = 0; i < sub.used; ++i) {
                                const auto& ev = i < sub.events.size() ? sub.events[i] : sub.extra[i - sub.events.size()];
                                trace->push(plan.core_image, ev.caller, ev.site, plan.core_image, ev.callee, ev.event);
                            }
                        }
                        emit(img, m, ins, plan.core_image, *e.target_method, res.status ? "unwind" : "return");
                        if (res.status) {
                            result.status = res.status;
                            result.image = res.image;
                            result.method = res.method;
                            result.il_offset = res.il_offset;
                            result.reason = res.reason;
                            return {};
                        }
                        push({ValTag::I32, static_cast<uint32_t>(res.value)});
                        break;
                    }
                    // Service calls
                    emit(img, m, ins, e.target_image, *e.target_method, "service");
                    switch (e.kind) {
                    case EdgeKind::SvcIsRefKey:
                        push({ValTag::I32, plan.key_is_str() ? 1u : 0u});
                        break;
                    case EdgeKind::SvcIsRefVal:
                        push({ValTag::I32, plan.val_is_str() ? 1u : 0u});
                        break;
                    case EdgeKind::SvcIsBitwiseEqStr:
                        push({ValTag::I32, 0u});
                        break;
                    case EdgeKind::SvcTypeFromHandle:
                        push(pop());
                        break;
                    case EdgeKind::SvcRmCtor:
                        (void)pop();
                        push({ValTag::ResMgr, 1});
                        break;
                    case EdgeKind::SvcRmGetString: {
                        const auto key = pop();
                        (void)pop(); // rm
                        SlotVal sv{ValTag::String, 1};
                        sv.text = plan.col_resources.at(key.text);
                        push(std::move(sv));
                        break;
                    }
                    case EdgeKind::SvcCoreSrGetRes: {
                        const auto key = pop();
                        SlotVal sv{ValTag::String, 1};
                        sv.text = plan.core_resources.at(key.text);
                        push(std::move(sv));
                        break;
                    }
                    case EdgeKind::SvcColStringFormat2: {
                        const auto arg0 = pop();
                        const auto pat = pop();
                        SlotVal sv{ValTag::String, 1};
                        if (arg0.tag == ValTag::BoxedI32) {
                            sv.text = linked_format(pat.text, 8, arg0.bits, nullptr);
                        } else {
                            const std::u16string arg_text = !arg0.text.empty() ? arg0.text
                                : (arg0.bits ? std::u16string(rt.strings.text(static_cast<uint32_t>(arg0.bits))) : std::u16string{});
                            sv.text = linked_format(pat.text, arg_text);
                        }
                        push(std::move(sv));
                        break;
                    }
                    case EdgeKind::SvcCoreStringFormat3: {
                        const auto arg1 = pop();
                        const auto arg0 = pop();
                        const auto pat = pop();
                        SlotVal sv{ValTag::String, 1};
                        sv.text = linked_format(pat.text, arg0.text, 8, arg1.bits, nullptr);
                        push(std::move(sv));
                        break;
                    }
                    case EdgeKind::SvcStringCompare: {
                        (void)pop(); // StringComparison.CurrentCulture (0)
                        const auto b_str = pop();
                        const auto a_str = pop();
                        const std::vector<uint32_t> cargs{static_cast<uint32_t>(b_str.bits)};
                        const auto cmp = rt.strings.culture(StringOp::CompareTo, static_cast<uint32_t>(a_str.bits), cargs);
                        push({ValTag::I32, cmp});
                        break;
                    }
                    case EdgeKind::SvcStringLength: {
                        const auto s = pop();
                        const auto len = s.bits ? static_cast<uint32_t>(rt.strings.text(static_cast<uint32_t>(s.bits)).size()) : 0u;
                        push({ValTag::I32, len});
                        break;
                    }
                    case EdgeKind::SvcStringEqualsHelper: {
                        const auto b_str = pop();
                        const auto a_str = pop();
                        const bool eq = rt.strings.text(static_cast<uint32_t>(a_str.bits)) ==
                                        rt.strings.text(static_cast<uint32_t>(b_str.bits));
                        push({ValTag::I32, eq ? 1u : 0u});
                        break;
                    }
                    case EdgeKind::SvcInt32ToDecStr: {
                        const auto v = pop();
                        SlotVal sv{ValTag::String, 1};
                        sv.text = int32_to_u16(as_i32(v));
                        push(std::move(sv));
                        break;
                    }
                    case EdgeKind::SvcCtorArgEx2: {
                        const auto param = pop();
                        const auto msg = pop();
                        rt.exception = {"System.ArgumentException", param.text, msg.text, false, 0, false};
                        push({ValTag::ExceptionObj, 1});
                        break;
                    }
                    case EdgeKind::SvcCtorArgOutOfRange3: {
                        const auto msg = pop();
                        const auto actual = pop();
                        const auto param = pop();
                        rt.exception = {"System.ArgumentOutOfRangeException", param.text, msg.text,
                                        true, as_i32(actual), false};
                        push({ValTag::ExceptionObj, 1});
                        break;
                    }
                    case EdgeKind::SvcCtorArgNull1: {
                        const auto param = pop();
                        rt.exception = {"System.ArgumentNullException", param.text,
                                        plan.core_resources.at(u"ArgumentNull_Generic"), false, 0, true};
                        push({ValTag::ExceptionObj, 1});
                        break;
                    }
                    case EdgeKind::SvcCtorKeyNotFound1: {
                        const auto msg = pop();
                        rt.exception = {"System.Collections.Generic.KeyNotFoundException", u"", msg.text, false, 0, false};
                        push({ValTag::ExceptionObj, 1});
                        break;
                    }
                    case EdgeKind::SvcCtorNotSupported1: {
                        const auto msg = pop();
                        rt.exception = {"System.NotSupportedException", u"", msg.text, false, 0, false};
                        push({ValTag::ExceptionObj, 1});
                        break;
                    }
                    default: throw StorageError{3, "unhandled SortedList service"};
                    }
                    break;
                }
                case 0x2a: { // ret
                    if (top) {
                        const auto ret = pop();
                        require(!top, "SortedList leftover stack on return");
                        return ret;
                    }
                    return {};
                }
                case 0x7a: { // throw
                    const auto ex = pop();
                    require(ex.tag == ValTag::ExceptionObj && rt.exception.type, "invalid SortedList throw");
                    emit(img, m, ins, img, m, "throw");
                    fail(6, img, m, ins.il, rt.exception.type);
                    return {};
                }
                default:
                    fail(3, img, m, ins.il, "unsupported SortedList instruction");
                    return {};
                }
                pc = next_pc;
            }
            fail(3, img, m, static_cast<uint32_t>(m.il_size), "missing SortedList return");
            return {};
        }
    };
};

}  // namespace sorted_list_detail

struct LinkedSortedList::Impl {
    // Concrete call uses plans[0] + root_body.
    // View dispatch uses plans[0..2] (IntInt, IntString, StringInt) + kl_body / vl_body.
    std::array<std::unique_ptr<sorted_list_detail::VariantPlan>, 3> plans{};
    sorted_list_detail::BodyId root_body = sorted_list_detail::BodyCount;
    sorted_list_detail::BodyId kl_body = sorted_list_detail::BodyCount;
    sorted_list_detail::BodyId vl_body = sorted_list_detail::BodyCount;

    size_t total_bytes() const noexcept {
        size_t total = 0;
        for (const auto& p : plans) if (p) total += p->bytes();
        return total;
    }
};


size_t LinkedSortedList::bytes() const noexcept {
    return impl_ ? impl_->total_bytes() : 0;
}

const Method& LinkedSortedList::view_target(uint32_t view_tag) const {
    require(is_view_ && impl_ && is_sorted_list_view(view_tag), "invalid SortedList view target");
    const auto v = sorted_list_view_variant(view_tag);
    const auto& p = *impl_->plans.at(static_cast<size_t>(v));
    const auto body_id = sorted_list_view_is_values(view_tag) ? impl_->vl_body : impl_->kl_body;
    require(body_id != sorted_list_detail::BodyCount && p.bodies[body_id].bound, "unbound SortedList view body");
    return *p.bodies[body_id].fn.method;
}

LinkedSortedList::LinkedSortedList(const Module& collections, const Module& core,
                                   SortedListVariant variant, uint32_t method_token)
    : is_view_(false), variant_(variant), collections_image_(&collections.image) {
    using namespace sorted_list_detail;
    auto impl = std::make_shared<Impl>();
    auto vp = std::make_unique<VariantPlan>();
    vp->variant = variant;
    VariantPlan::Binder binder(*vp, collections, core);

    const auto& m = definition(collections, method_token);
    require(collections.owners.at(method_token) == vp->sl_type, "SortedList method owner mismatch");
    const Type key_type{vp->key_is_str() ? Kind::String : Kind::I32};
    const Type val_type{vp->val_is_str() ? Kind::String : Kind::I32};
    const Type int_type{Kind::I32};
    const Type key_view_type = vp->key_is_str() ? Type{Kind::StringList} : list_interface::writable;
    const Type val_view_type = vp->val_is_str() ? Type{Kind::StringList} : list_interface::writable;
    const Type out_val_type = vp->val_is_str() ? Type{Kind::ReferenceAddress} : Type{Kind::ByRef};
    receiver_ = {sorted_list_variant_kind(variant)};

    BodyId root = BodyCount;
    if (m.name == ".ctor") {
        constructs_ = true;
        if (m.parameter_count == 0) {
            root = SlCtor0;
            signature_ = {{}, {}, true};
        } else if (m.parameter_count == 1) {
            const auto sig = metadata::MethodSignatureReader(collections.pe, collections.tables).read(m.token);
            if (sig.signature.children.at(1).kind == E::I4) {
                root = SlCtorCap;
                signature_ = {{}, {int_type}, true};
            } else {
                require(variant == SortedListVariant::IntInt, "comparer ctor only supported for IntInt");
                root = SlCtorComp;
                signature_ = {{}, {{Kind::IntComparer}}, true};
            }
        } else if (m.parameter_count == 2) {
            require(variant == SortedListVariant::IntInt, "comparer ctor only supported for IntInt");
            root = SlCtorCapComp;
            signature_ = {{}, {int_type, {Kind::IntComparer}}, true};
        }
    } else if (m.name == "Add" && m.parameter_count == 2) {
        root = SlAdd; signature_ = {{}, {key_type, val_type}, true};
    } else if (m.name == "get_Capacity" && m.parameter_count == 0) {
        root = SlGetCap; signature_ = {int_type, {}, true};
    } else if (m.name == "set_Capacity" && m.parameter_count == 1) {
        root = SlSetCap; signature_ = {{}, {int_type}, true};
    } else if (m.name == "get_Comparer" && m.parameter_count == 0) {
        require(variant == SortedListVariant::IntInt, "get_Comparer only supported for IntInt");
        root = SlGetComp; signature_ = {{Kind::IntComparer}, {}, true};
    } else if (m.name == "get_Count" && m.parameter_count == 0) {
        root = SlGetCount; signature_ = {int_type, {}, true};
    } else if (m.name == "get_Keys" && m.parameter_count == 0) {
        root = SlGetKeys; signature_ = {key_view_type, {}, true};
    } else if (m.name == "get_Values" && m.parameter_count == 0) {
        root = SlGetValues; signature_ = {val_view_type, {}, true};
    } else if (m.name == "Clear" && m.parameter_count == 0) {
        root = SlClear; signature_ = {{}, {}, true};
    } else if (m.name == "ContainsKey" && m.parameter_count == 1) {
        root = SlContainsKey; signature_ = {int_type, {key_type}, true};
    } else if (m.name == "ContainsValue" && m.parameter_count == 1) {
        root = SlContainsValue; signature_ = {int_type, {val_type}, true};
    } else if (m.name == "GetKeyAtIndex" && m.parameter_count == 1) {
        root = SlGetKeyAt; signature_ = {key_type, {int_type}, true};
    } else if (m.name == "GetValueAtIndex" && m.parameter_count == 1) {
        root = SlGetValAt; signature_ = {val_type, {int_type}, true};
    } else if (m.name == "SetValueAtIndex" && m.parameter_count == 2) {
        root = SlSetValAt; signature_ = {{}, {int_type, val_type}, true};
    } else if (m.name == "get_Item" && m.parameter_count == 1) {
        root = SlGetItem; signature_ = {val_type, {key_type}, true};
    } else if (m.name == "set_Item" && m.parameter_count == 2) {
        root = SlSetItem; signature_ = {{}, {key_type, val_type}, true};
    } else if (m.name == "IndexOfKey" && m.parameter_count == 1) {
        root = SlIndexOfKey; signature_ = {int_type, {key_type}, true};
    } else if (m.name == "IndexOfValue" && m.parameter_count == 1) {
        root = SlIndexOfValue; signature_ = {int_type, {val_type}, true};
    } else if (m.name == "TryGetValue" && m.parameter_count == 2) {
        root = SlTryGetValue; signature_ = {int_type, {key_type, out_val_type}, true};
    } else if (m.name == "RemoveAt" && m.parameter_count == 1) {
        root = SlRemoveAt; signature_ = {{}, {int_type}, true};
    } else if (m.name == "Remove" && m.parameter_count == 1) {
        root = SlRemove; signature_ = {int_type, {key_type}, true};
    } else if (m.name == "TrimExcess" && m.parameter_count == 0) {
        root = SlTrimExcess; signature_ = {{}, {}, true};
    }
    require(root != BodyCount, "unsupported SortedList member");
    binder.bind_body(root);
    require(vp->bodies[root].fn.method == &m, "SortedList root MethodDef mismatch");

    // Post-bind completeness invariants so tampered IL cannot drop required callees.
    if (root == SlAdd) require(vp->bodies[SlInsert].bound && vp->bodies[CoreArrBinSearch].bound, "incomplete Add graph");
    if (root == SlSetCap) require(vp->copy3_key && vp->copy3_val, "incomplete set_Capacity graph");
    if (root == SlInsert) require(vp->bodies[SlEnsureCap].bound && vp->copy5_key && vp->copy5_val, "incomplete Insert graph");
    if (root == SlRemoveAt) require(vp->copy5_key && vp->copy5_val, "incomplete RemoveAt graph");
    if (root == SlClear) {
        if (vp->key_is_str()) require(vp->clear_key != nullptr, "missing Clear key ref plan");
        if (vp->val_is_str()) require(vp->clear_val != nullptr, "missing Clear val ref plan");
    }

    root_method_ = &m;
    impl->root_body = root;
    impl->plans[static_cast<size_t>(variant)] = std::move(vp);
    impl_ = std::move(impl);
}

LinkedSortedList::LinkedSortedList(const Module& collections, const Module& core,
                                   uint8_t element_tag, std::string_view interface_method_name,
                                   uint32_t parameter_count)
    : is_view_(true), view_element_(element_tag), collections_image_(&collections.image) {
    using namespace sorted_list_detail;
    require(element_tag == 8 || element_tag == 14, "unsupported SortedList view element");
    auto impl = std::make_shared<Impl>();

    BodyId kl = BodyCount, vl = BodyCount;
    if (interface_method_name == "get_Count" && parameter_count == 0) { kl = KlGetCount; vl = VlGetCount; }
    else if (interface_method_name == "get_IsReadOnly" && parameter_count == 0) { kl = KlIsReadOnly; vl = VlIsReadOnly; }
    else if (interface_method_name == "Add" && parameter_count == 1) { kl = KlAdd; vl = VlAdd; }
    else if (interface_method_name == "Clear" && parameter_count == 0) { kl = KlClear; vl = VlClear; }
    else if (interface_method_name == "Contains" && parameter_count == 1) { kl = KlContains; vl = VlContains; }
    else if (interface_method_name == "CopyTo" && parameter_count == 2) { kl = KlCopyTo; vl = VlCopyTo; }
    else if (interface_method_name == "Insert" && parameter_count == 2) { kl = KlInsert; vl = VlInsert; }
    else if (interface_method_name == "get_Item" && parameter_count == 1) { kl = KlGetItem; vl = VlGetItem; }
    else if (interface_method_name == "set_Item" && parameter_count == 2) { kl = KlSetItem; vl = VlSetItem; }
    else if (interface_method_name == "IndexOf" && parameter_count == 1) { kl = KlIndexOf; vl = VlIndexOf; }
    else if (interface_method_name == "Remove" && parameter_count == 1) { kl = KlRemove; vl = VlRemove; }
    else if (interface_method_name == "RemoveAt" && parameter_count == 1) { kl = KlRemoveAt; vl = VlRemoveAt; }
    require(kl != BodyCount && vl != BodyCount, "unsupported SortedList view method");

    impl->kl_body = kl;
    impl->vl_body = vl;

    // Bind every variant whose KeyList or ValueList exposes `element_tag`.
    for (const auto v : {SortedListVariant::IntInt, SortedListVariant::IntString, SortedListVariant::StringInt}) {
        const bool want_k = (v == SortedListVariant::StringInt) ? (element_tag == 14) : (element_tag == 8);
        const bool want_v = (v == SortedListVariant::IntString) ? (element_tag == 14) : (element_tag == 8);
        if (!want_k && !want_v) continue;
        auto vp = std::make_unique<VariantPlan>();
        vp->variant = v;
        VariantPlan::Binder binder(*vp, collections, core);
        if (want_k) binder.bind_body(kl);
        if (want_v) binder.bind_body(vl);
        if (!root_method_) root_method_ = want_k ? vp->bodies[kl].fn.method : vp->bodies[vl].fn.method;
        impl->plans[static_cast<size_t>(v)] = std::move(vp);
    }

    const Type elem_type{element_tag == 14 ? Kind::String : Kind::I32};
    const Type arr_type{element_tag == 14 ? Kind::StringArray : Kind::Array};
    const Type int_type{Kind::I32};
    if (kl == KlGetCount || kl == KlIsReadOnly) signature_ = {int_type, {}, true};
    else if (kl == KlAdd) signature_ = {{}, {elem_type}, true};
    else if (kl == KlClear) signature_ = {{}, {}, true};
    else if (kl == KlContains || kl == KlRemove) signature_ = {int_type, {elem_type}, true};
    else if (kl == KlCopyTo) signature_ = {{}, {arr_type, int_type}, true};
    else if (kl == KlInsert || kl == KlSetItem) signature_ = {{}, {int_type, elem_type}, true};
    else if (kl == KlGetItem) signature_ = {elem_type, {int_type}, true};
    else if (kl == KlIndexOf) signature_ = {int_type, {elem_type}, true};
    else if (kl == KlRemoveAt) signature_ = {{}, {int_type}, true};
    receiver_ = element_tag == 14 ? Type{Kind::StringList} : list_interface::writable;
    impl_ = std::move(impl);
}

interp::Result LinkedSortedList::execute(Runtime& runtime, uint32_t receiver_id,
                                         const std::array<uint32_t, 3>& raw_args,
                                         const interp::Options& options, Trace* trace) const {
    using namespace sorted_list_detail;
    if (trace) trace->clear();
    runtime.has_out = false;
    runtime.out_bits = 0;
    runtime.out_kind = Kind::Void;
    runtime.return_view_tag = 0;
    runtime.exception = {};
    interp::Result result{};
    if (is_view_ || !impl_ || !receiver_id) {
        result.status = 3;
        result.reason = "invalid SortedList execution site";
        return result;
    }
    const auto& vp = *impl_->plans[static_cast<size_t>(variant_)];
    const auto root = impl_->root_body;
    if (!options.max_depth) {
        result.status = 7;
        result.image = vp.col_image;
        result.method = root_method_;
        result.reason = "SortedList call depth";
        return result;
    }
    if (options.on_enter) options.on_enter(options.user, *root_method_, 1);

    std::array<SlotVal, 6> args{};
    args[0] = {ValTag::Receiver, receiver_id};
    const auto& params = signature_.parameters;
    for (size_t i = 0; i < params.size(); ++i) {
        const auto pk = params[i].kind;
        if (pk == Kind::String) args[i + 1] = {ValTag::String, raw_args[i]};
        else if (pk == Kind::ByRef || pk == Kind::ReferenceAddress) args[i + 1] = {ValTag::OutRef, 0};
        else if (pk == Kind::IntComparer) args[i + 1] = {ValTag::Comparer, raw_args[i]};
        else args[i + 1] = {ValTag::I32, raw_args[i]};
    }

    VariantPlan::Runner runner{vp, runtime, receiver_id, 0, options, result, trace};
    try {
        const auto out = runner.run_body(root, args, 1);
        if (!result.status) {
            if (out.tag == ValTag::ViewReceiver) {
                result.value = static_cast<int32_t>(out.bits);
                runtime.return_view_tag = sorted_list_view_tag(variant_, root == SlGetValues);
            } else if (out.tag == ValTag::I32 || out.tag == ValTag::String || out.tag == ValTag::Comparer) {
                result.value = static_cast<int32_t>(static_cast<uint32_t>(out.bits));
            }
        }
    } catch (const StorageError& err) {
        result.status = err.status;
        result.image = vp.col_image;
        result.method = root_method_;
        result.reason = err.reason;
    }
    return result;
}

interp::Result LinkedSortedList::execute_view(Runtime& runtime, uint32_t view_id, uint32_t view_tag,
                                              const std::array<uint32_t, 3>& raw_args,
                                              const interp::Options& options, Trace* trace) const {
    using namespace sorted_list_detail;
    if (trace) trace->clear();
    runtime.has_out = false;
    runtime.out_bits = 0;
    runtime.out_kind = Kind::Void;
    runtime.return_view_tag = 0;
    runtime.exception = {};
    interp::Result result{};
    if (!is_view_ || !impl_ || !view_id || !is_sorted_list_view(view_tag)) {
        result.status = 3;
        result.reason = "invalid SortedList view execution site";
        return result;
    }
    const auto& v = runtime.ref_lists.view(view_id);
    const auto variant = sorted_list_view_variant(view_tag);
    const bool is_values = sorted_list_view_is_values(view_tag);
    if (v.variant != variant || v.is_values != is_values || !impl_->plans[static_cast<size_t>(variant)]) {
        result.status = 3;
        result.reason = "mismatched SortedList view tag";
        return result;
    }
    const auto& vp = *impl_->plans[static_cast<size_t>(variant)];
    const auto body_id = is_values ? impl_->vl_body : impl_->kl_body;
    const auto& target_m = *vp.bodies[body_id].fn.method;
    if (!options.max_depth) {
        result.status = 7;
        result.image = vp.col_image;
        result.method = &target_m;
        result.reason = "SortedList view call depth";
        return result;
    }
    if (options.on_enter) options.on_enter(options.user, target_m, 1);

    std::array<SlotVal, 6> args{};
    args[0] = {ValTag::ViewReceiver, view_id};
    uint32_t dest_arr = 0;
    const auto& params = signature_.parameters;
    for (size_t i = 0; i < params.size(); ++i) {
        const auto pk = params[i].kind;
        if (pk == Kind::String) args[i + 1] = {ValTag::String, raw_args[i]};
        else if (pk == Kind::Array || pk == Kind::StringArray) {
            args[i + 1] = {ValTag::DestArr, raw_args[i]};
            dest_arr = raw_args[i];
        } else args[i + 1] = {ValTag::I32, raw_args[i]};
    }

    VariantPlan::Runner runner{vp, runtime, v.owner_id, view_id, options, result, trace};
    runner.dest_arr_id = dest_arr;
    try {
        const auto out = runner.run_body(body_id, args, 1);
        if (!result.status && (out.tag == ValTag::I32 || out.tag == ValTag::String)) {
            result.value = static_cast<int32_t>(static_cast<uint32_t>(out.bits));
        }
    } catch (const StorageError& err) {
        result.status = err.status;
        result.image = vp.col_image;
        result.method = &target_m;
        result.reason = err.reason;
    }
    return result;
}
