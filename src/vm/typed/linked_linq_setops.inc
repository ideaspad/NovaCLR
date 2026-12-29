// Linked .NET 10.0.14 System.Linq.dll + CoreLib HashSet<T> IL binder and executor.
// Included twice:
//   - NOVACLR_LINQ_SETOPS_BIND    in src/vm/managed_calls.cpp
//   - NOVACLR_LINQ_SETOPS_EXECUTE in src/vm/typed/execute.cpp

#ifdef NOVACLR_LINQ_SETOPS_BIND

namespace novaclr::vm {
namespace {

bool ls_hex_matches(const metadata::Image& image, std::string_view hex) {
    if (hex.size() != image.sha256.size() * 2) return false;
    constexpr char digits[] = "0123456789abcdef";
    size_t pos = 0;
    for (const auto b : image.sha256) {
        if (hex[pos++] != digits[b >> 4] || hex[pos++] != digits[b & 15]) return false;
    }
    return true;
}

void ls_check_caller_refs(const typed::Module& source) {
    const auto& t = source.tables;
    constexpr std::array<uint8_t, 8> ms_pkt{0xb0, 0x3f, 0x5f, 0x7f, 0x11, 0xd5, 0x0a, 0x3a};
    for (uint32_t r = 1; r <= t.count(35); ++r) {
        const auto name = t.string(t.get(35, r, 6));
        if (name != "System.Linq" && name != "System.Runtime") continue;
        const auto major = t.get(35, r, 0);
        const auto minor = t.get(35, r, 1);
        const auto build = t.get(35, r, 2);
        const auto rev = t.get(35, r, 3);
        const auto pkt = t.blob(t.get(35, r, 5));
        if (major != 10 || minor != 0 || build != 0 || rev != 0 || pkt.size != 8)
            throw metadata::ParseError{5, 0, "unapproved assembly reference version for linked LINQ"};
        for (size_t i = 0; i < 8; ++i) {
            if (source.image.bytes[pkt.offset + i] != ms_pkt[i])
                throw metadata::ParseError{5, 0, "unapproved assembly reference key for linked LINQ"};
        }
    }
}

struct LsModuleIndex {
    const typed::Module& mod;
    std::map<uint32_t, uint32_t> enclosing; // nested TypeDef rid -> enclosing TypeDef rid

    explicit LsModuleIndex(const typed::Module& m) : mod(m) {
        const auto& t = m.tables;
        for (uint32_t r = 1; r <= t.count(41); ++r) {
            enclosing[t.get(41, r, 0)] = t.get(41, r, 1);
        }
    }

    uint32_t find_type_opt(std::string_view ns, std::string_view name, uint32_t enc = 0) const {
        const auto& t = mod.tables;
        const uint32_t enc_rid = enc & 0xffffffu;
        for (uint32_t r = 1; r <= t.count(2); ++r) {
            if (t.string(t.get(2, r, 1)) != name) continue;
            if (enc_rid) {
                const auto it = enclosing.find(r);
                if (it == enclosing.end() || it->second != enc_rid) continue;
                return 0x02000000u | r;
            }
            if (enclosing.count(r)) continue;
            if (t.string(t.get(2, r, 2)) != ns) continue;
            return 0x02000000u | r;
        }
        return 0;
    }

    uint32_t find_type(std::string_view ns, std::string_view name, uint32_t enc = 0) const {
        const uint32_t tok = find_type_opt(ns, name, enc);
        if (!tok) throw metadata::ParseError{5, 0, "missing expected type in linked BCL image"};
        return tok;
    }

    std::pair<uint32_t, uint32_t> method_range(uint32_t td) const {
        const auto& t = mod.tables;
        const uint32_t rid = td & 0xffffffu;
        const uint32_t begin = t.get(2, rid, 5);
        const uint32_t end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        return {begin, end};
    }

    bool sig_contains_type(uint32_t mrow, std::string_view type_name) const {
        const auto& t = mod.tables;
        const auto blob = t.blob(t.get(6, mrow, 4));
        const auto& bytes = mod.image.bytes;
        const auto read_u = [&](size_t& p) -> uint32_t {
            if (p >= blob.offset + blob.size) return 0;
            uint32_t b = bytes[p++];
            if ((b & 0x80u) == 0) return b;
            if ((b & 0xc0u) == 0x80u && p < blob.offset + blob.size)
                return ((b & 0x3fu) << 8) | bytes[p++];
            if (p + 2 < blob.offset + blob.size) {
                uint32_t v = ((b & 0x1fu) << 24) | (uint32_t(bytes[p]) << 16) |
                             (uint32_t(bytes[p + 1]) << 8) | bytes[p + 2];
                p += 3;
                return v;
            }
            return 0;
        };
        const size_t end = blob.offset + blob.size;
        for (size_t p = blob.offset; p < end; ++p) {
            const uint8_t b = bytes[p];
            if (b != 0x11 && b != 0x12) continue;
            size_t q = p + 1;
            const uint32_t coded = read_u(q);
            const uint32_t tag = coded & 3u;
            const uint32_t rid = coded >> 2;
            if (tag == 0 && rid && rid <= t.count(2) && t.string(t.get(2, rid, 1)) == type_name)
                return true;
            if (tag == 1 && rid && rid <= t.count(1) && t.string(t.get(1, rid, 1)) == type_name)
                return true;
        }
        return false;
    }

    uint8_t sig_first_param_byte(uint32_t mrow) const {
        const auto& t = mod.tables;
        const auto blob = t.blob(t.get(6, mrow, 4));
        const auto& bytes = mod.image.bytes;
        size_t p = blob.offset;
        const size_t end = blob.offset + blob.size;
        if (p >= end) return 0;
        const uint8_t cc = bytes[p++];
        const auto read_u = [&]() -> uint32_t {
            if (p >= end) return 0;
            uint32_t b = bytes[p++];
            if ((b & 0x80u) == 0) return b;
            if ((b & 0xc0u) == 0x80u && p < end) return ((b & 0x3fu) << 8) | bytes[p++];
            if (p + 2 < end) {
                uint32_t v = ((b & 0x1fu) << 24) | (uint32_t(bytes[p]) << 16) |
                             (uint32_t(bytes[p + 1]) << 8) | bytes[p + 2];
                p += 3;
                return v;
            }
            return 0;
        };
        if (cc & 0x10u) read_u(); // gen param count
        const uint32_t pcnt = read_u();
        if (!pcnt || p >= end) return 0;
        // Skip return type (for constructors it's 0x01 Void, for simple static methods handle basic skips).
        std::function<void()> skip_type = [&]() {
            if (p >= end) return;
            const uint8_t e = bytes[p++];
            if (e == 0x11 || e == 0x12) { read_u(); }
            else if (e == 0x13 || e == 0x1e) { read_u(); }
            else if (e == 0x10 || e == 0x1d || e == 0x0f || e == 0x45) { skip_type(); }
            else if (e == 0x1f || e == 0x20) { read_u(); skip_type(); }
            else if (e == 0x15) {
                skip_type();
                const uint32_t n = read_u();
                for (uint32_t i = 0; i < n; ++i) skip_type();
            }
        };
        skip_type();
        return p < end ? bytes[p] : 0;
    }

    bool sig_ends_with(uint32_t mrow, std::initializer_list<uint8_t> suffix) const {
        const auto blob = mod.tables.blob(mod.tables.get(6, mrow, 4));
        if (blob.size < suffix.size()) return false;
        size_t pos = blob.offset + blob.size - suffix.size();
        for (const uint8_t b : suffix) {
            if (mod.image.bytes[pos++] != b) return false;
        }
        return true;
    }

    template <class Pred>
    uint32_t find_method(uint32_t td, std::string_view name, int32_t pcount, Pred pred) const {
        const auto [begin, end] = method_range(td);
        for (uint32_t r = begin; r < end; ++r) {
            const auto& m = mod.image.methods.at(r - 1);
            if (m.name != name) continue;
            if (pcount >= 0 && static_cast<int32_t>(m.parameter_count) != pcount) continue;
            if (!pred(r, m)) continue;
            return m.token;
        }
        throw metadata::ParseError{5, 0, "missing expected method in linked BCL image"};
    }

    uint32_t find_method(uint32_t td, std::string_view name, int32_t pcount = -1) const {
        return find_method(td, name, pcount, [](uint32_t, const metadata::Method&) { return true; });
    }

    uint32_t find_method_opt(uint32_t td, std::string_view name, int32_t pcount = -1) const {
        const auto [begin, end] = method_range(td);
        for (uint32_t r = begin; r < end; ++r) {
            const auto& m = mod.image.methods.at(r - 1);
            if (m.name != name) continue;
            if (pcount >= 0 && static_cast<int32_t>(m.parameter_count) != pcount) continue;
            return m.token;
        }
        return 0;
    }

    std::string type_name_from_token(uint32_t tok) const {
        const auto& t = mod.tables;
        const uint32_t tbl = tok >> 24;
        const uint32_t rid = tok & 0xffffffu;
        if (tbl == 2 && rid && rid <= t.count(2)) return std::string(t.string(t.get(2, rid, 1)));
        if (tbl == 1 && rid && rid <= t.count(1)) return std::string(t.string(t.get(1, rid, 1)));
        if (tbl == 27 && rid && rid <= t.count(27)) {
            const auto blob = t.blob(t.get(27, rid, 0));
            const auto& bytes = mod.image.bytes;
            size_t p = blob.offset;
            const size_t end = blob.offset + blob.size;
            if (p >= end) return "";
            const auto read_u = [&]() -> uint32_t {
                if (p >= end) return 0;
                uint32_t b = bytes[p++];
                if ((b & 0x80u) == 0) return b;
                if ((b & 0xc0u) == 0x80u && p < end) return ((b & 0x3fu) << 8) | bytes[p++];
                if (p + 2 < end) {
                    uint32_t v = ((b & 0x1fu) << 24) | (uint32_t(bytes[p]) << 16) |
                                 (uint32_t(bytes[p + 1]) << 8) | bytes[p + 2];
                    p += 3;
                    return v;
                }
                return 0;
            };
            const uint8_t kind = bytes[p++];
            if (kind == 0x13) return "T";
            if (kind == 0x1e) return "M";
            if (kind == 0x1d) {
                if (p < end && (bytes[p] == 0x13 || bytes[p] == 0x1e)) return "T[]";
                if (p < end && bytes[p] == 0x08) return "Int32[]";
                if (p < end && bytes[p] == 0x15) {
                    ++p;
                    if (p < end && (bytes[p] == 0x11 || bytes[p] == 0x12)) {
                        ++p;
                        const uint32_t coded = read_u();
                        const uint32_t ttok = ((coded & 3u) == 0 ? 0x02000000u : 0x01000000u) | (coded >> 2);
                        return type_name_from_token(ttok) + "[]";
                    }
                }
                return "Array";
            }
            if (kind == 0x15 && p < end && (bytes[p] == 0x11 || bytes[p] == 0x12)) {
                ++p;
                const uint32_t coded = read_u();
                const uint32_t ttok = ((coded & 3u) == 0 ? 0x02000000u : 0x01000000u) | (coded >> 2);
                return type_name_from_token(ttok);
            }
        }
        return "";
    }

    uint32_t type_def_from_spec(uint32_t tok) const {
        const auto& t = mod.tables;
        const uint32_t tbl = tok >> 24;
        const uint32_t rid = tok & 0xffffffu;
        if (tbl == 2) return tok;
        if (tbl == 27 && rid && rid <= t.count(27)) {
            const auto blob = t.blob(t.get(27, rid, 0));
            const auto& bytes = mod.image.bytes;
            size_t p = blob.offset;
            const size_t end = blob.offset + blob.size;
            if (p + 2 <= end && bytes[p] == 0x15 && (bytes[p + 1] == 0x11 || bytes[p + 1] == 0x12)) {
                p += 2;
                uint32_t coded = 0;
                uint32_t b = bytes[p++];
                if ((b & 0x80u) == 0) coded = b;
                else if ((b & 0xc0u) == 0x80u && p < end) coded = ((b & 0x3fu) << 8) | bytes[p++];
                else if (p + 2 < end) {
                    coded = ((b & 0x1fu) << 24) | (uint32_t(bytes[p]) << 16) |
                            (uint32_t(bytes[p + 1]) << 8) | bytes[p + 2];
                }
                if ((coded & 3u) == 0) return 0x02000000u | (coded >> 2);
            }
        }
        return 0;
    }

    std::pair<bool, uint32_t> member_sig_info(uint32_t blob_idx) const {
        const auto blob = mod.tables.blob(blob_idx);
        if (blob.size < 2) return {false, 0};
        const auto& bytes = mod.image.bytes;
        size_t p = blob.offset;
        const size_t end = blob.offset + blob.size;
        const uint8_t cc = bytes[p++];
        const bool has_this = (cc & 0x20u) != 0;
        const auto read_u = [&]() -> uint32_t {
            if (p >= end) return 0;
            uint32_t b = bytes[p++];
            if ((b & 0x80u) == 0) return b;
            if ((b & 0xc0u) == 0x80u && p < end) return ((b & 0x3fu) << 8) | bytes[p++];
            return 0;
        };
        if (cc & 0x10u) read_u();
        const uint32_t pcnt = read_u();
        return {has_this, pcnt};
    }

    std::u16string read_user_string(uint32_t tok) const {
        if ((tok >> 24) != 0x70u) return {};
        return metadata::UserStringHeap(mod.pe).read_with_control_flags(tok, 0, 0x00ffffffu);
    }
};

}  // namespace

const typed::LinkedLinqSetOps* ManagedCalls::linq_setops() const {
    return index_ ? index_->linq_setops.get() : nullptr;
}

const typed::LinkedLinqSetOps* ManagedCalls::bind_linq_setops(const typed::Module& source, bool required) {
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (index.linq_setops) return index.linq_setops.get();
    if (!index.catalog.has_simple_name("System.Linq")) {
        if (required) throw ParseError{5, 0, "System.Linq.dll is required for linked LINQ set operations"};
        return nullptr;
    }
    ls_check_caller_refs(source);
    const auto linq_idx = index.catalog.bind(typed::linq_setops::linq_assembly);
    const auto core_idx = index.catalog.bind(core_identity);
    const auto rt_idx = index.catalog.bind(runtime_identity);
    const auto& linq = index.modules.at(linq_idx)->view();
    const auto& core = index.modules.at(core_idx)->view();
    const auto& rt = index.modules.at(rt_idx)->view();
    if (!ls_hex_matches(linq.image, typed::linq_setops::linq_sha256) ||
        !ls_hex_matches(core.image, typed::linq_setops::core_sha256) ||
        !ls_hex_matches(rt.image, typed::linq_setops::runtime_sha256)) {
        throw ParseError{5, 0, "unapproved .NET 10.0.14 assembly digest for linked LINQ"};
    }

    auto out = std::make_unique<typed::LinkedLinqSetOps>();
    out->linq = &linq;
    out->core = &core;
    out->runtime = &rt;

    LsModuleIndex li(linq);
    LsModuleIndex ci(core);

    // 1. Resolve System.Linq.dll TypeDefs
    out->td_enumerable = li.find_type("System.Linq", "Enumerable");
    out->td_iterator = li.find_type("", "Iterator`1", out->td_enumerable);
    out->td_ap_base = li.find_type("", "AppendPrependIterator`1", out->td_enumerable);
    out->td_ap1 = li.find_type("", "AppendPrepend1Iterator`1", out->td_enumerable);
    out->td_apn = li.find_type("", "AppendPrependN`1", out->td_enumerable);
    out->td_concat_base = li.find_type("", "ConcatIterator`1", out->td_enumerable);
    out->td_concat2 = li.find_type("", "Concat2Iterator`1", out->td_enumerable);
    out->td_concatn = li.find_type("", "ConcatNIterator`1", out->td_enumerable);
    out->td_distinct = li.find_type("", "DistinctIterator`1", out->td_enumerable);
    out->td_union_base = li.find_type("", "UnionIterator`1", out->td_enumerable);
    out->td_union2 = li.find_type("", "UnionIterator2`1", out->td_enumerable);
    out->td_unionn = li.find_type("", "UnionIteratorN`1", out->td_enumerable);
    out->td_except_sm = li.find_type("", "<ExceptIterator>d__88`1", out->td_enumerable);
    out->td_intersect_sm = li.find_type("", "<IntersectIterator>d__121`1", out->td_enumerable);
    out->td_zip2_sm = li.find_type("", "<ZipIterator>d__361`2", out->td_enumerable);
    out->td_zip3_sm = li.find_type("", "<ZipIterator>d__362`3", out->td_enumerable);
    out->td_node = li.find_type("System.Linq", "SingleLinkedNode`1");
    out->td_seg_builder = li.find_type("System.Collections.Generic", "SegmentedArrayBuilder`1");
    out->td_utilities = li.find_type("System.Linq", "Utilities");
    out->td_throw_helper = li.find_type("System.Linq", "ThrowHelper");
    out->td_sr = li.find_type("System", "SR");

    // 2. Resolve System.Linq.dll MethodDefs
    const auto no_func = [&](uint32_t r, const Method&) { return !li.sig_contains_type(r, "Func`2"); };
    const auto has_func3 = [&](uint32_t r, const Method&) { return li.sig_contains_type(r, "Func`3"); };
    const auto ends_mvar0 = [&](uint32_t r, const Method&) { return li.sig_ends_with(r, {0x1e, 0}); };

    out->m_append = li.find_method(out->td_enumerable, "Append", 2);
    out->m_prepend = li.find_method(out->td_enumerable, "Prepend", 2);
    out->m_concat = li.find_method(out->td_enumerable, "Concat", 2);
    out->m_distinct1 = li.find_method(out->td_enumerable, "Distinct", 1);
    out->m_distinct2 = li.find_method(out->td_enumerable, "Distinct", 2);
    out->m_except1 = li.find_method(out->td_enumerable, "Except", 2);
    out->m_except2 = li.find_method(out->td_enumerable, "Except", 3);
    out->m_except_iter = li.find_method(out->td_enumerable, "ExceptIterator", 3);
    out->m_intersect1 = li.find_method(out->td_enumerable, "Intersect", 2);
    out->m_intersect2 = li.find_method(out->td_enumerable, "Intersect", 3);
    out->m_intersect_iter = li.find_method(out->td_enumerable, "IntersectIterator", 3);
    out->m_union1 = li.find_method(out->td_enumerable, "Union", 2);
    out->m_union2 = li.find_method(out->td_enumerable, "Union", 3);
    out->m_zip2 = li.find_method(out->td_enumerable, "Zip", 2);
    out->m_zip3 = li.find_method(out->td_enumerable, "Zip", 3, has_func3);
    out->m_zip2_iter = li.find_method(out->td_enumerable, "ZipIterator", 2);
    out->m_zip3_iter = li.find_method(out->td_enumerable, "ZipIterator", 3, has_func3);
    out->m_is_empty_array = li.find_method(out->td_enumerable, "IsEmptyArray", 1);
    out->m_is_size_opt = li.find_method(out->td_enumerable, "get_IsSizeOptimized", 0);
    out->m_empty = li.find_method(out->td_enumerable, "Empty", 0);
    out->m_to_array = li.find_method(out->td_enumerable, "ToArray", 1);
    out->m_icoll_to_array = li.find_method(out->td_enumerable, "ICollectionToArray", 1);
    out->m_enum_to_array = li.find_method(out->td_enumerable, "<ToArray>g__EnumerableToArray|324_0", 1);
    out->m_count = li.find_method(out->td_enumerable, "Count", 1);
    out->m_any = li.find_method(out->td_enumerable, "Any", 1);
    out->m_try_non_enum_count = li.find_method(out->td_enumerable, "TryGetNonEnumeratedCount", 2);
    out->m_first = li.find_method(out->td_enumerable, "First", 1);
    out->m_first_or_def1 = li.find_method(out->td_enumerable, "FirstOrDefault", 1);
    out->m_first_or_def2 = li.find_method(out->td_enumerable, "FirstOrDefault", 2, ends_mvar0);
    out->m_try_first = li.find_method(out->td_enumerable, "TryGetFirst", 2, no_func);
    out->m_try_first_non = li.find_method(out->td_enumerable, "TryGetFirstNonIterator", 2);
    out->m_last = li.find_method(out->td_enumerable, "Last", 1);
    out->m_last_or_def1 = li.find_method(out->td_enumerable, "LastOrDefault", 1);
    out->m_last_or_def2 = li.find_method(out->td_enumerable, "LastOrDefault", 2, ends_mvar0);
    out->m_try_last = li.find_method(out->td_enumerable, "TryGetLast", 2, no_func);
    out->m_try_last_non = li.find_method(out->td_enumerable, "TryGetLastNonIterator", 2);
    out->m_single = li.find_method(out->td_enumerable, "Single", 1);
    out->m_single_or_def1 = li.find_method(out->td_enumerable, "SingleOrDefault", 1);
    out->m_single_or_def2 = li.find_method(out->td_enumerable, "SingleOrDefault", 2, ends_mvar0);
    out->m_try_single = li.find_method(out->td_enumerable, "TryGetSingle", 2, no_func);
    out->m_are_cmp_equal = li.find_method(out->td_utilities, "AreEqualityComparersEqual", 2);
    out->m_throw_arg_null = li.find_method(out->td_throw_helper, "ThrowArgumentNullException", 1);
    out->m_throw_arg_oor = li.find_method(out->td_throw_helper, "ThrowArgumentOutOfRangeException", 1);
    out->m_throw_no_elem = li.find_method(out->td_throw_helper, "ThrowNoElementsException", 0);
    out->m_throw_more_one = li.find_method(out->td_throw_helper, "ThrowMoreThanOneElementException", 0);
    out->m_throw_not_supp = li.find_method(out->td_throw_helper, "ThrowNotSupportedException", 0);
    out->m_throw_overflow = li.find_method(out->td_throw_helper, "ThrowOverflowException", 0);
    out->m_get_arg_str = li.find_method(out->td_throw_helper, "GetArgumentString", 1);
    out->m_sr_no_elem = li.find_method(out->td_sr, "get_NoElements", 0);
    out->m_sr_more_one = li.find_method(out->td_sr, "get_MoreThanOneElement", 0);

    // Iterator<T>
    out->m_iter_ctor = li.find_method(out->td_iterator, ".ctor", 0);
    out->m_iter_current = li.find_method(out->td_iterator, "get_Current", 0);
    out->m_iter_dispose = li.find_method(out->td_iterator, "Dispose", 0);
    out->m_iter_get_enum = li.find_method(out->td_iterator, "GetEnumerator", 0);
    out->m_iter_iface_get_enum = li.find_method(out->td_iterator, "System.Collections.Generic.IEnumerable<TSource>.GetEnumerator", 0);
    out->m_iter_try_first = li.find_method(out->td_iterator, "TryGetFirst", 1);
    out->m_iter_try_last = li.find_method(out->td_iterator, "TryGetLast", 1);

    // AppendPrepend*
    out->m_ap_ctor = li.find_method(out->td_ap_base, ".ctor", 1);
    out->m_ap_get_src = li.find_method(out->td_ap_base, "GetSourceEnumerator", 0);
    out->m_ap_load = li.find_method(out->td_ap_base, "LoadFromEnumerator", 0);
    out->m_ap_dispose = li.find_method(out->td_ap_base, "Dispose", 0);
    out->m_ap1_ctor = li.find_method(out->td_ap1, ".ctor", 3);
    out->m_ap1_clone = li.find_method(out->td_ap1, "Clone", 0);
    out->m_ap1_move = li.find_method(out->td_ap1, "MoveNext", 0);
    out->m_ap1_append = li.find_method(out->td_ap1, "Append", 1);
    out->m_ap1_prepend = li.find_method(out->td_ap1, "Prepend", 1);
    out->m_ap1_lazy_to_arr = li.find_method(out->td_ap1, "LazyToArray", 0);
    out->m_ap1_to_arr = li.find_method(out->td_ap1, "ToArray", 0);
    out->m_ap1_get_count = li.find_method(out->td_ap1, "GetCount", 1);
    out->m_ap1_try_first = li.find_method(out->td_ap1, "TryGetFirst", 1);
    out->m_ap1_try_last = li.find_method(out->td_ap1, "TryGetLast", 1);
    out->m_apn_ctor = li.find_method(out->td_apn, ".ctor", 5);
    out->m_apn_clone = li.find_method(out->td_apn, "Clone", 0);
    out->m_apn_move = li.find_method(out->td_apn, "MoveNext", 0);
    out->m_apn_append = li.find_method(out->td_apn, "Append", 1);
    out->m_apn_prepend = li.find_method(out->td_apn, "Prepend", 1);
    out->m_apn_lazy_to_arr = li.find_method(out->td_apn, "LazyToArray", 0);
    out->m_apn_to_arr = li.find_method(out->td_apn, "ToArray", 0);
    out->m_apn_get_count = li.find_method(out->td_apn, "GetCount", 1);

    // Concat*
    out->m_cat_ctor = li.find_method(out->td_concat_base, ".ctor", 0);
    out->m_cat_dispose = li.find_method(out->td_concat_base, "Dispose", 0);
    out->m_cat_move = li.find_method(out->td_concat_base, "MoveNext", 0);
    out->m_cat2_ctor = li.find_method(out->td_concat2, ".ctor", 2);
    out->m_cat2_clone = li.find_method(out->td_concat2, "Clone", 0);
    out->m_cat2_concat = li.find_method(out->td_concat2, "Concat", 1);
    out->m_cat2_get_enum = li.find_method(out->td_concat2, "GetEnumerable", 1);
    out->m_cat2_get_count = li.find_method(out->td_concat2, "GetCount", 1);
    out->m_cat2_to_arr = li.find_method(out->td_concat2, "ToArray", 0);
    out->m_cat2_try_first = li.find_method(out->td_concat2, "TryGetFirst", 1);
    out->m_cat2_try_last = li.find_method(out->td_concat2, "TryGetLast", 1);
    out->m_catn_ctor = li.find_method(out->td_concatn, ".ctor", 4);
    out->m_catn_prev = li.find_method(out->td_concatn, "get_PreviousN", 0);
    out->m_catn_clone = li.find_method(out->td_concatn, "Clone", 0);
    out->m_catn_concat = li.find_method(out->td_concatn, "Concat", 1);
    out->m_catn_get_enum = li.find_method(out->td_concatn, "GetEnumerable", 1);
    out->m_catn_get_count = li.find_method(out->td_concatn, "GetCount", 1);
    out->m_catn_to_arr = li.find_method(out->td_concatn, "ToArray", 0);
    out->m_catn_lazy_arr = li.find_method(out->td_concatn, "LazyToArray", 0);
    out->m_catn_pre_arr = li.find_method(out->td_concatn, "PreallocatingToArray", 0);
    out->m_catn_try_first = li.find_method(out->td_concatn, "TryGetFirst", 1);
    out->m_catn_try_last = li.find_method(out->td_concatn, "TryGetLast", 1);

    // Distinct
    out->m_dist_ctor = li.find_method(out->td_distinct, ".ctor", 2);
    out->m_dist_clone = li.find_method(out->td_distinct, "Clone", 0);
    out->m_dist_move = li.find_method(out->td_distinct, "MoveNext", 0);
    out->m_dist_dispose = li.find_method(out->td_distinct, "Dispose", 0);
    out->m_dist_to_arr = li.find_method(out->td_distinct, "ToArray", 0);
    out->m_dist_get_count = li.find_method(out->td_distinct, "GetCount", 1);
    out->m_dist_try_first = li.find_method(out->td_distinct, "TryGetFirst", 1);

    // Union*
    out->m_uni_ctor = li.find_method(out->td_union_base, ".ctor", 1);
    out->m_uni_dispose = li.find_method(out->td_union_base, "Dispose", 0);
    out->m_uni_set_enum = li.find_method(out->td_union_base, "SetEnumerator", 1);
    out->m_uni_store_first = li.find_method(out->td_union_base, "StoreFirst", 0);
    out->m_uni_get_next = li.find_method(out->td_union_base, "GetNext", 0);
    out->m_uni_move = li.find_method(out->td_union_base, "MoveNext", 0);
    out->m_uni_fill_set = li.find_method(out->td_union_base, "FillSet", 0);
    out->m_uni_to_arr = li.find_method(out->td_union_base, "ToArray", 0);
    out->m_uni_get_count = li.find_method(out->td_union_base, "GetCount", 1);
    out->m_uni_try_first = li.find_method(out->td_union_base, "TryGetFirst", 1);
    out->m_uni2_ctor = li.find_method(out->td_union2, ".ctor", 3);
    out->m_uni2_clone = li.find_method(out->td_union2, "Clone", 0);
    out->m_uni2_get_enum = li.find_method(out->td_union2, "GetEnumerable", 1);
    out->m_uni2_union = li.find_method(out->td_union2, "Union", 1);
    out->m_unin_ctor = li.find_method(out->td_unionn, ".ctor", 3);
    out->m_unin_clone = li.find_method(out->td_unionn, "Clone", 0);
    out->m_unin_get_enum = li.find_method(out->td_unionn, "GetEnumerable", 1);
    out->m_unin_union = li.find_method(out->td_unionn, "Union", 1);

    // State machines: Except / Intersect / Zip2 / Zip3
    out->m_exc_ctor = li.find_method(out->td_except_sm, ".ctor", 1);
    out->m_exc_dispose = li.find_method(out->td_except_sm, "System.IDisposable.Dispose", 0);
    out->m_exc_move = li.find_method(out->td_except_sm, "MoveNext", 0);
    out->m_exc_fin1 = li.find_method(out->td_except_sm, "<>m__Finally1", 0);
    out->m_exc_cur = li.find_method(out->td_except_sm, "System.Collections.Generic.IEnumerator<TSource>.get_Current", 0);
    out->m_exc_get_enum = li.find_method(out->td_except_sm, "System.Collections.Generic.IEnumerable<TSource>.GetEnumerator", 0);

    out->m_int_ctor = li.find_method(out->td_intersect_sm, ".ctor", 1);
    out->m_int_dispose = li.find_method(out->td_intersect_sm, "System.IDisposable.Dispose", 0);
    out->m_int_move = li.find_method(out->td_intersect_sm, "MoveNext", 0);
    out->m_int_fin1 = li.find_method(out->td_intersect_sm, "<>m__Finally1", 0);
    out->m_int_cur = li.find_method(out->td_intersect_sm, "System.Collections.Generic.IEnumerator<TSource>.get_Current", 0);
    out->m_int_get_enum = li.find_method(out->td_intersect_sm, "System.Collections.Generic.IEnumerable<TSource>.GetEnumerator", 0);

    out->m_zip2_ctor = li.find_method(out->td_zip2_sm, ".ctor", 1);
    out->m_zip2_dispose = li.find_method(out->td_zip2_sm, "System.IDisposable.Dispose", 0);
    out->m_zip2_move = li.find_method(out->td_zip2_sm, "MoveNext", 0);
    out->m_zip2_fin1 = li.find_method(out->td_zip2_sm, "<>m__Finally1", 0);
    out->m_zip2_fin2 = li.find_method(out->td_zip2_sm, "<>m__Finally2", 0);
    out->m_zip2_cur = li.find_method(out->td_zip2_sm, "System.Collections.Generic.IEnumerator<System.ValueTuple<TFirst,TSecond>>.get_Current", 0);
    out->m_zip2_get_enum = li.find_method(out->td_zip2_sm, "System.Collections.Generic.IEnumerable<System.ValueTuple<TFirst,TSecond>>.GetEnumerator", 0);

    out->m_zip3_ctor = li.find_method(out->td_zip3_sm, ".ctor", 1);
    out->m_zip3_dispose = li.find_method(out->td_zip3_sm, "System.IDisposable.Dispose", 0);
    out->m_zip3_move = li.find_method(out->td_zip3_sm, "MoveNext", 0);
    out->m_zip3_fin1 = li.find_method(out->td_zip3_sm, "<>m__Finally1", 0);
    out->m_zip3_fin2 = li.find_method(out->td_zip3_sm, "<>m__Finally2", 0);
    out->m_zip3_cur = li.find_method(out->td_zip3_sm, "System.Collections.Generic.IEnumerator<TResult>.get_Current", 0);
    out->m_zip3_get_enum = li.find_method(out->td_zip3_sm, "System.Collections.Generic.IEnumerable<TResult>.GetEnumerator", 0);

    // SingleLinkedNode<T>
    out->m_node_ctor1 = li.find_method(out->td_node, ".ctor", 1);
    out->m_node_ctor2 = li.find_method(out->td_node, ".ctor", 2);
    out->m_node_item = li.find_method(out->td_node, "get_Item", 0);
    out->m_node_linked = li.find_method(out->td_node, "get_Linked", 0);
    out->m_node_add = li.find_method(out->td_node, "Add", 1);
    out->m_node_get = li.find_method(out->td_node, "GetNode", 1);
    out->m_node_to_arr = li.find_method(out->td_node, "ToArray", 1);
    out->m_node_fill = li.find_method(out->td_node, "Fill", 1);
    out->m_node_fill_rev = li.find_method(out->td_node, "FillReversed", 1);

    // SegmentedArrayBuilder<T>
    out->m_seg_ctor = li.find_method(out->td_seg_builder, ".ctor", 1);
    out->m_seg_dispose = li.find_method(out->td_seg_builder, "Dispose", 0);
    out->m_seg_return = li.find_method(out->td_seg_builder, "ReturnArrays", 1);
    out->m_seg_count = li.find_method(out->td_seg_builder, "get_Count", 0);
    out->m_seg_add = li.find_method(out->td_seg_builder, "Add", 1);
    out->m_seg_add_slow = li.find_method(out->td_seg_builder, "AddSlow", 1);
    out->m_seg_add_range = li.find_method(out->td_seg_builder, "AddRange", 1);
    out->m_seg_add_non_icoll = li.find_method(out->td_seg_builder, "AddNonICollectionRange", 1);
    out->m_seg_add_non_inlined = li.find_method(out->td_seg_builder, "AddNonICollectionRangeInlined", 1);
    out->m_seg_to_arr0 = li.find_method(out->td_seg_builder, "ToArray", 0);
    out->m_seg_to_arr1 = li.find_method(out->td_seg_builder, "ToArray", 1);
    out->m_seg_to_span = li.find_method(out->td_seg_builder, "ToSpan", 1);
    out->m_seg_to_span_inlined = li.find_method(out->td_seg_builder, "ToSpanInlined", 1);
    out->m_seg_expand = li.find_method(out->td_seg_builder, "Expand", 1);

    // 3. Resolve System.Private.CoreLib.dll TypeDefs & MethodDefs
    out->td_core_hashset = ci.find_type("System.Collections.Generic", "HashSet`1");
    out->td_core_hash_helpers = ci.find_type("System.Collections", "HashHelpers");
    out->td_core_string = ci.find_type("System", "String");
    out->td_core_nonrand = ci.find_type("System.Collections.Generic", "NonRandomizedStringEqualityComparer");
    out->td_core_bitops = ci.find_type("System.Numerics", "BitOperations");
    out->td_core_throw_helper = ci.find_type("System", "ThrowHelper");
    out->td_core_sr = ci.find_type("System", "SR");

    out->c_hs_ctor0 = ci.find_method(out->td_core_hashset, ".ctor", 0);
    out->c_hs_ctor_cmp = ci.find_method(out->td_core_hashset, ".ctor", 1,
        [&](uint32_t r, const Method&) { return ci.sig_contains_type(r, "IEqualityComparer`1"); });
    out->c_hs_ctor_cap_cmp = ci.find_method(out->td_core_hashset, ".ctor", 2,
        [&](uint32_t r, const Method&) { return ci.sig_first_param_byte(r) == 0x08; });
    out->c_hs_ctor_enum_cmp = ci.find_method(out->td_core_hashset, ".ctor", 2,
        [&](uint32_t r, const Method&) { return ci.sig_contains_type(r, "IEnumerable`1"); });
    out->c_hs_add = ci.find_method(out->td_core_hashset, "Add", 1);
    out->c_hs_add_if = ci.find_method(out->td_core_hashset, "AddIfNotPresent", 2);
    out->c_hs_remove = ci.find_method(out->td_core_hashset, "Remove", 1);
    out->c_hs_union_with = ci.find_method(out->td_core_hashset, "UnionWith", 1);
    out->c_hs_get_count = ci.find_method(out->td_core_hashset, "get_Count", 0);
    out->c_hs_copy2 = ci.find_method(out->td_core_hashset, "CopyTo", 2);
    out->c_hs_copy3 = ci.find_method(out->td_core_hashset, "CopyTo", 3);
    out->c_hs_init = ci.find_method(out->td_core_hashset, "Initialize", 1);
    out->c_hs_resize0 = ci.find_method(out->td_core_hashset, "Resize", 0);
    out->c_hs_resize2 = ci.find_method(out->td_core_hashset, "Resize", 2);
    out->c_hs_get_bucket = ci.find_method(out->td_core_hashset, "GetBucketRef", 1);
    out->c_hs_trim0 = ci.find_method(out->td_core_hashset, "TrimExcess", 0);
    out->c_hs_trim1 = ci.find_method(out->td_core_hashset, "TrimExcess", 1);
    out->c_hs_construct_from = ci.find_method(out->td_core_hashset, "ConstructFrom", 1);
    out->c_hs_eq_cmp = ci.find_method(out->td_core_hashset, "EffectiveEqualityComparersAreEqual", 2);

    out->c_hh_primes_prop = ci.find_method(out->td_core_hash_helpers, "get_Primes", 0);
    out->c_hh_get_prime = ci.find_method(out->td_core_hash_helpers, "GetPrime", 1);
    out->c_hh_expand_prime = ci.find_method(out->td_core_hash_helpers, "ExpandPrime", 1);
    out->c_hh_is_prime = ci.find_method(out->td_core_hash_helpers, "IsPrime", 1);
    out->c_hh_get_mult = ci.find_method(out->td_core_hash_helpers, "GetFastModMultiplier", 1);
    out->c_hh_fast_mod = ci.find_method(out->td_core_hash_helpers, "FastMod", 3);

    out->c_str_nonrand_hash = ci.find_method(out->td_core_string, "GetNonRandomizedHashCode", 0,
        [](uint32_t, const Method& m) { return (m.flags & 0x10u) == 0; });
    out->c_str_equals2 = ci.find_method(out->td_core_string, "Equals", 2,
        [&](uint32_t r, const Method& m) {
            return (m.flags & 0x10u) != 0 && ci.sig_ends_with(r, {0x0e, 0x0e});
        });
    out->c_bitops_rotl = ci.find_method(out->td_core_bitops, "RotateLeft", 2,
        [&](uint32_t r, const Method&) { return ci.sig_first_param_byte(r) == 0x09; });
    out->c_nonrand_get_cmp = ci.find_method(out->td_core_nonrand, "GetStringComparer", 1);
    out->c_nonrand_equals = ci.find_method(out->td_core_nonrand, "Equals", 2);
    out->c_nonrand_hash = ci.find_method(out->td_core_nonrand, "GetHashCode", 1);
    out->c_th_arg_null = ci.find_method(out->td_core_throw_helper, "ThrowArgumentNullException", 1,
        [&](uint32_t r, const Method&) { return ci.sig_contains_type(r, "ExceptionArgument"); });
    out->c_th_arg_oor = ci.find_method(out->td_core_throw_helper, "ThrowArgumentOutOfRangeException", 1,
        [&](uint32_t r, const Method&) { return ci.sig_contains_type(r, "ExceptionArgument"); });
    out->c_th_get_arg = ci.find_method(out->td_core_throw_helper, "GetArgumentName", 1);

    // 4. Decode all IL bodies (including EH clauses!)
    const auto decode_one = [&](const typed::Module& mod, uint32_t tok,
                                std::map<uint32_t, typed::Function>& dest) {
        if (!tok || dest.count(tok)) return;
        const auto& m = mod.image.methods.at((tok & 0xffffffu) - 1);
        typed::Function fn;
        fn.method = &m;
        fn.origin = &mod.image;
        typed::decode(mod, fn);
        if (m.has_sections) typed::decode_handlers(mod, fn);
        out->il_bytes += m.il_size;
        dest.emplace(tok, std::move(fn));
    };

    const uint32_t linq_methods[] = {
        out->m_append, out->m_prepend, out->m_concat,
        out->m_distinct1, out->m_distinct2,
        out->m_except1, out->m_except2, out->m_except_iter,
        out->m_intersect1, out->m_intersect2, out->m_intersect_iter,
        out->m_union1, out->m_union2,
        out->m_zip2, out->m_zip3, out->m_zip2_iter, out->m_zip3_iter,
        out->m_is_empty_array, out->m_is_size_opt, out->m_empty,
        out->m_to_array, out->m_icoll_to_array, out->m_enum_to_array,
        out->m_count, out->m_any, out->m_try_non_enum_count,
        out->m_first, out->m_first_or_def1, out->m_first_or_def2, out->m_try_first, out->m_try_first_non,
        out->m_last, out->m_last_or_def1, out->m_last_or_def2, out->m_try_last, out->m_try_last_non,
        out->m_single, out->m_single_or_def1, out->m_single_or_def2, out->m_try_single,
        out->m_are_cmp_equal,
        out->m_throw_arg_null, out->m_throw_arg_oor, out->m_throw_no_elem, out->m_throw_more_one,
        out->m_throw_not_supp, out->m_throw_overflow, out->m_get_arg_str,
        out->m_iter_ctor, out->m_iter_current, out->m_iter_dispose, out->m_iter_get_enum,
        out->m_iter_iface_get_enum, out->m_iter_try_first, out->m_iter_try_last,
        out->m_ap_ctor, out->m_ap_get_src, out->m_ap_load, out->m_ap_dispose,
        out->m_ap1_ctor, out->m_ap1_clone, out->m_ap1_move, out->m_ap1_append, out->m_ap1_prepend,
        out->m_ap1_lazy_to_arr, out->m_ap1_to_arr, out->m_ap1_get_count, out->m_ap1_try_first, out->m_ap1_try_last,
        out->m_apn_ctor, out->m_apn_clone, out->m_apn_move, out->m_apn_append, out->m_apn_prepend,
        out->m_apn_lazy_to_arr, out->m_apn_to_arr, out->m_apn_get_count,
        out->m_cat_ctor, out->m_cat_dispose, out->m_cat_move,
        out->m_cat2_ctor, out->m_cat2_clone, out->m_cat2_concat, out->m_cat2_get_enum,
        out->m_cat2_get_count, out->m_cat2_to_arr, out->m_cat2_try_first, out->m_cat2_try_last,
        out->m_catn_ctor, out->m_catn_prev, out->m_catn_clone, out->m_catn_concat, out->m_catn_get_enum,
        out->m_catn_get_count, out->m_catn_to_arr, out->m_catn_lazy_arr, out->m_catn_pre_arr,
        out->m_catn_try_first, out->m_catn_try_last,
        out->m_dist_ctor, out->m_dist_clone, out->m_dist_move, out->m_dist_dispose,
        out->m_dist_to_arr, out->m_dist_get_count, out->m_dist_try_first,
        out->m_uni_ctor, out->m_uni_dispose, out->m_uni_set_enum, out->m_uni_store_first,
        out->m_uni_get_next, out->m_uni_move, out->m_uni_fill_set, out->m_uni_to_arr,
        out->m_uni_get_count, out->m_uni_try_first,
        out->m_uni2_ctor, out->m_uni2_clone, out->m_uni2_get_enum, out->m_uni2_union,
        out->m_unin_ctor, out->m_unin_clone, out->m_unin_get_enum, out->m_unin_union,
        out->m_exc_ctor, out->m_exc_dispose, out->m_exc_move, out->m_exc_fin1, out->m_exc_cur, out->m_exc_get_enum,
        out->m_int_ctor, out->m_int_dispose, out->m_int_move, out->m_int_fin1, out->m_int_cur, out->m_int_get_enum,
        out->m_zip2_ctor, out->m_zip2_dispose, out->m_zip2_move, out->m_zip2_fin1, out->m_zip2_fin2, out->m_zip2_cur, out->m_zip2_get_enum,
        out->m_zip3_ctor, out->m_zip3_dispose, out->m_zip3_move, out->m_zip3_fin1, out->m_zip3_fin2, out->m_zip3_cur, out->m_zip3_get_enum,
        out->m_node_ctor1, out->m_node_ctor2, out->m_node_item, out->m_node_linked,
        out->m_node_add, out->m_node_get, out->m_node_to_arr, out->m_node_fill, out->m_node_fill_rev,
        out->m_seg_ctor, out->m_seg_dispose, out->m_seg_return, out->m_seg_count,
        out->m_seg_add, out->m_seg_add_slow, out->m_seg_add_range, out->m_seg_add_non_icoll,
        out->m_seg_add_non_inlined, out->m_seg_to_arr0, out->m_seg_to_arr1,
        out->m_seg_to_span, out->m_seg_to_span_inlined, out->m_seg_expand,
    };
    for (const uint32_t tok : linq_methods) decode_one(linq, tok, out->linq_bodies);

    const uint32_t core_methods[] = {
        out->c_hs_ctor0, out->c_hs_ctor_cmp, out->c_hs_ctor_cap_cmp, out->c_hs_ctor_enum_cmp,
        out->c_hs_add, out->c_hs_add_if, out->c_hs_remove, out->c_hs_union_with,
        out->c_hs_get_count, out->c_hs_copy2, out->c_hs_copy3,
        out->c_hs_init, out->c_hs_resize0, out->c_hs_resize2, out->c_hs_get_bucket,
        out->c_hs_trim0, out->c_hs_trim1, out->c_hs_construct_from, out->c_hs_eq_cmp,
        out->c_hh_primes_prop, out->c_hh_get_prime, out->c_hh_expand_prime, out->c_hh_is_prime,
        out->c_hh_get_mult, out->c_hh_fast_mod,
        out->c_str_nonrand_hash, out->c_str_equals2, out->c_bitops_rotl,
        out->c_nonrand_get_cmp, out->c_nonrand_equals, out->c_nonrand_hash,
        out->c_th_arg_null, out->c_th_arg_oor, out->c_th_get_arg,
    };
    for (const uint32_t tok : core_methods) decode_one(core, tok, out->core_bodies);

    // 5. Read CoreLib HashHelpers.Primes 288-byte #RVA directly from get_Primes IL ldtoken
    {
        const auto& fn = out->core_bodies.at(out->c_hh_primes_prop);
        uint32_t primes_field = 0;
        for (const auto& ins : fn.code) {
            if (ins.op == 0xd0 && (ins.operand >> 24) == 4u) { primes_field = ins.operand; break; }
        }
        if (!primes_field) throw ParseError{5, 0, "missing HashHelpers.Primes RVA field"};
        out->primes_rva = metadata::read_core_byte_data(core.pe, core.tables, primes_field, 288u);
        if (out->primes_rva.size() != 288u) throw ParseError{5, 0, "unexpected HashHelpers.Primes size"};
    }

    // 6. Load System.Linq SR strings directly from System.Linq.dll embedded resources
    const uint32_t td_fx_sr = li.find_type("FxResources.System.Linq", "SR");
    out->msg_no_elements = typed::linked_resource(linq, td_fx_sr, u"NoElements");
    out->msg_more_than_one = typed::linked_resource(linq, td_fx_sr, u"MoreThanOneElement");

    // 7. Populate CoreLib service MethodDef tokens for audit events
    const auto add_svc = [&](const std::string& key, std::string_view ns, std::string_view tname,
                             std::string_view mname, int32_t pcnt = -1) {
        const uint32_t td = ci.find_type_opt(ns, tname);
        if (!td) return;
        const uint32_t m = ci.find_method_opt(td, mname, pcnt);
        if (m) out->service_tokens[key] = m;
    };
    add_svc("IEnumerable`1::GetEnumerator", "System.Collections.Generic", "IEnumerable`1", "GetEnumerator", 0);
    add_svc("IEnumerator`1::get_Current", "System.Collections.Generic", "IEnumerator`1", "get_Current", 0);
    add_svc("IEnumerator::MoveNext", "System.Collections", "IEnumerator", "MoveNext", 0);
    add_svc("IDisposable::Dispose", "System", "IDisposable", "Dispose", 0);
    add_svc("ICollection`1::get_Count", "System.Collections.Generic", "ICollection`1", "get_Count", 0);
    add_svc("ICollection`1::CopyTo", "System.Collections.Generic", "ICollection`1", "CopyTo", 2);
    add_svc("ICollection::get_Count", "System.Collections", "ICollection", "get_Count", 0);
    add_svc("IList`1::get_Item", "System.Collections.Generic", "IList`1", "get_Item", 1);
    add_svc("EqualityComparer`1::get_Default", "System.Collections.Generic", "EqualityComparer`1", "get_Default", 0);
    add_svc("EqualityComparer`1::Equals", "System.Collections.Generic", "EqualityComparer`1", "Equals", 2);
    add_svc("IEqualityComparer`1::Equals", "System.Collections.Generic", "IEqualityComparer`1", "Equals", 2);
    add_svc("IEqualityComparer`1::GetHashCode", "System.Collections.Generic", "IEqualityComparer`1", "GetHashCode", 1);
    add_svc("StringComparer::get_Ordinal", "System", "StringComparer", "get_Ordinal", 0);
    add_svc("StringComparer::get_OrdinalIgnoreCase", "System", "StringComparer", "get_OrdinalIgnoreCase", 0);
    add_svc("Object::.ctor", "System", "Object", ".ctor", 0);
    add_svc("Object::Equals", "System", "Object", "Equals", 1);
    add_svc("Object::GetHashCode", "System", "Object", "GetHashCode", 0);
    add_svc("Environment::get_CurrentManagedThreadId", "System", "Environment", "get_CurrentManagedThreadId", 0);
    add_svc("Type::GetTypeFromHandle", "System", "Type", "GetTypeFromHandle", 1);
    add_svc("Type::get_IsValueType", "System", "Type", "get_IsValueType", 0);
    add_svc("Type::op_Equality", "System", "Type", "op_Equality", 2);
    add_svc("RuntimeHelpers::IsReferenceOrContainsReferences", "System.Runtime.CompilerServices", "RuntimeHelpers", "IsReferenceOrContainsReferences", 0);
    add_svc("RuntimeHelpers::CreateSpan", "System.Runtime.CompilerServices", "RuntimeHelpers", "CreateSpan", 1);
    add_svc("Array::Empty", "System", "Array", "Empty", 0);
    add_svc("Array::Clear", "System", "Array", "Clear", 1);
    add_svc("Array::Clear3", "System", "Array", "Clear", 3);
    add_svc("Array::Copy", "System", "Array", "Copy", 3);
    add_svc("Array::Clone", "System", "Array", "Clone", 0);
    add_svc("Array::get_MaxLength", "System", "Array", "get_MaxLength", 0);
    add_svc("GC::AllocateUninitializedArray", "System", "GC", "AllocateUninitializedArray", 2);
    add_svc("ArrayPool`1::get_Shared", "System.Buffers", "ArrayPool`1", "get_Shared", 0);
    add_svc("ArrayPool`1::Rent", "System.Buffers", "ArrayPool`1", "Rent", 1);
    add_svc("ArrayPool`1::Return", "System.Buffers", "ArrayPool`1", "Return", 2);
    add_svc("Span`1::op_Implicit", "System", "Span`1", "op_Implicit", 1);
    add_svc("Span`1::get_Length", "System", "Span`1", "get_Length", 0);
    add_svc("Span`1::get_Item", "System", "Span`1", "get_Item", 1);
    add_svc("Span`1::Slice1", "System", "Span`1", "Slice", 1);
    add_svc("Span`1::Slice2", "System", "Span`1", "Slice", 2);
    add_svc("Span`1::CopyTo", "System", "Span`1", "CopyTo", 1);
    add_svc("ReadOnlySpan`1::op_Implicit", "System", "ReadOnlySpan`1", "op_Implicit", 1);
    add_svc("ReadOnlySpan`1::get_Length", "System", "ReadOnlySpan`1", "get_Length", 0);
    add_svc("ReadOnlySpan`1::get_Item", "System", "ReadOnlySpan`1", "get_Item", 1);
    add_svc("ReadOnlySpan`1::get_IsEmpty", "System", "ReadOnlySpan`1", "get_IsEmpty", 0);
    add_svc("ReadOnlySpan`1::Slice1", "System", "ReadOnlySpan`1", "Slice", 1);
    add_svc("ReadOnlySpan`1::Slice2", "System", "ReadOnlySpan`1", "Slice", 2);
    add_svc("ReadOnlySpan`1::CopyTo", "System", "ReadOnlySpan`1", "CopyTo", 1);
    add_svc("MemoryExtensions::AsSpan", "System", "MemoryExtensions", "AsSpan", 2);
    add_svc("Math::Min", "System", "Math", "Min", 2);
    add_svc("Math::Max", "System", "Math", "Max", 2);
    add_svc("Math::Sqrt", "System", "Math", "Sqrt", 1);
    add_svc("Unsafe::NullRef", "System.Runtime.CompilerServices", "Unsafe", "NullRef", 0);
    add_svc("String::get_Length", "System", "String", "get_Length", 0);
    add_svc("String::EqualsHelper", "System", "String", "EqualsHelper", 2);
    add_svc("Func`3::Invoke", "System", "Func`3", "Invoke", 2);
    add_svc("ValueTuple`2::.ctor", "System", "ValueTuple`2", ".ctor", 2);
    add_svc("ArgumentNullException::.ctor", "System", "ArgumentNullException", ".ctor", 1);
    add_svc("ArgumentOutOfRangeException::.ctor", "System", "ArgumentOutOfRangeException", ".ctor", 1);
    add_svc("ArgumentOutOfRangeException::ThrowIfNegative", "System", "ArgumentOutOfRangeException", "ThrowIfNegative", 2);
    add_svc("ArgumentOutOfRangeException::ThrowIfLessThan", "System", "ArgumentOutOfRangeException", "ThrowIfLessThan", 3);
    add_svc("InvalidOperationException::.ctor", "System", "InvalidOperationException", ".ctor", 1);
    add_svc("NotSupportedException::.ctor", "System", "NotSupportedException", ".ctor", 0);
    add_svc("OverflowException::.ctor", "System", "OverflowException", ".ctor", 0);
    add_svc("ArgumentException::.ctor", "System", "ArgumentException", ".ctor", 1);

    // 8. Pre-resolve all call/field/type/string operands in decoded bodies
    const auto resolve_module_operands = [&](const LsModuleIndex& mi, bool in_core,
                                             const std::map<uint32_t, typed::Function>& bodies,
                                             std::map<uint32_t, typed::LinkedLinqSetOps::ResolvedRef>& refs,
                                             std::map<uint32_t, typed::LinkedLinqSetOps::ResolvedField>& fields,
                                             std::map<uint32_t, std::string>& types,
                                             std::map<uint32_t, std::u16string>& ustrings) {
        const auto& t = mi.mod.tables;
        const auto& my_bodies = in_core ? out->core_bodies : out->linq_bodies;
        const auto resolve_call_tok = [&](uint32_t tok) {
            if (refs.count(tok)) return;
            typed::LinkedLinqSetOps::ResolvedRef r{};
            uint32_t base_tok = tok;
            if ((tok >> 24) == 43u) {
                const uint32_t m = t.get(43, tok & 0xffffffu, 0);
                base_tok = ((m & 1u) ? 0x0a000000u : 0x06000000u) | (m >> 1);
            }
            const uint32_t btbl = base_tok >> 24;
            const uint32_t brid = base_tok & 0xffffffu;
            if (btbl == 6u && brid && brid <= mi.mod.image.methods.size()) {
                const auto& m = mi.mod.image.methods.at(brid - 1);
                r.in_core = in_core;
                r.def_token = my_bodies.count(base_tok) ? base_tok : 0u;
                r.owner = m.type;
                const auto pos = r.owner.find_last_of(".+");
                if (pos != std::string::npos) r.owner = r.owner.substr(pos + 1);
                r.name = m.name;
                r.param_count = m.parameter_count;
                r.has_this = (m.flags & 0x10u) == 0;
            } else if (btbl == 10u && brid && brid <= t.count(10)) {
                const uint32_t parent = t.get(10, brid, 0);
                const uint32_t ptag = parent & 7u;
                const uint32_t prid = parent >> 3;
                const uint32_t ptok = (ptag == 0 ? 0x02000000u : ptag == 1 ? 0x01000000u :
                                       ptag == 4 ? 0x1b000000u : 0u) | prid;
                r.owner = mi.type_name_from_token(ptok);
                r.name = std::string(t.string(t.get(10, brid, 1)));
                const auto [ht, pc] = mi.member_sig_info(t.get(10, brid, 2));
                r.has_this = ht;
                r.param_count = pc;
                // Resolve same-module TypeDef/TypeSpec MethodDef target if decoded
                const uint32_t td = mi.type_def_from_spec(ptok);
                if (td) {
                    uint32_t found_def = 0;
                    const auto [mb, me] = mi.method_range(td);
                    for (uint32_t mr = mb; mr < me; ++mr) {
                        const auto& cand = mi.mod.image.methods.at(mr - 1);
                        if (cand.name != r.name || cand.parameter_count != r.param_count) continue;
                        if (((cand.flags & 0x10u) == 0) != r.has_this) continue;
                        if (!my_bodies.count(cand.token)) continue;
                        // Disambiguate HashSet<T>.ctor(1) / .ctor(2) / Enumerable overloads by signature blob bytes
                        if (td == out->td_core_hashset && r.name == ".ctor" && r.param_count == 2) {
                            const auto rb = t.blob(t.get(10, brid, 2));
                            const auto mb_blob = t.blob(t.get(6, mr, 4));
                            if (rb.size != mb_blob.size) continue;
                            bool eq = true;
                            for (size_t k = 0; k < rb.size; ++k) {
                                if (mi.mod.image.bytes[rb.offset + k] != mi.mod.image.bytes[mb_blob.offset + k]) { eq = false; break; }
                            }
                            if (!eq) continue;
                        }
                        if (td == out->td_enumerable && r.name == "Zip" && r.param_count == 3) {
                            if (cand.token != out->m_zip3) continue;
                        }
                        if (td == out->td_enumerable && r.name == "ZipIterator" && r.param_count == 3) {
                            if (cand.token != out->m_zip3_iter) continue;
                        }
                        found_def = cand.token;
                        break;
                    }
                    if (found_def) {
                        r.in_core = in_core;
                        r.def_token = found_def;
                    }
                } else if (!in_core && r.owner == "HashSet`1") {
                    // Cross-module call from System.Linq.dll -> CoreLib HashSet<T>
                    r.in_core = true;
                    if (r.name == ".ctor") {
                        if (r.param_count == 0) r.def_token = out->c_hs_ctor0;
                        else if (r.param_count == 1) r.def_token = out->c_hs_ctor_cmp;
                        else if (r.param_count == 2) {
                            // Distinguish (Int32, IEqualityComparer) vs (IEnumerable, IEqualityComparer)
                            const auto blob = t.blob(t.get(10, brid, 2));
                            bool is_int_first = false;
                            if (blob.size >= 4 && mi.mod.image.bytes[blob.offset + 3] == 0x08) is_int_first = true;
                            r.def_token = is_int_first ? out->c_hs_ctor_cap_cmp : out->c_hs_ctor_enum_cmp;
                        }
                    } else if (r.name == "Add" && r.param_count == 1) r.def_token = out->c_hs_add;
                    else if (r.name == "Remove" && r.param_count == 1) r.def_token = out->c_hs_remove;
                    else if (r.name == "UnionWith" && r.param_count == 1) r.def_token = out->c_hs_union_with;
                    else if (r.name == "get_Count" && r.param_count == 0) r.def_token = out->c_hs_get_count;
                    else if (r.name == "CopyTo" && r.param_count == 2) r.def_token = out->c_hs_copy2;
                }
            }
            refs.emplace(tok, std::move(r));
        };
        const auto resolve_field_tok = [&](uint32_t tok) {
            if (fields.count(tok)) return;
            typed::LinkedLinqSetOps::ResolvedField f{};
            const uint32_t tbl = tok >> 24;
            const uint32_t rid = tok & 0xffffffu;
            if (tbl == 4u && rid && rid <= t.count(4)) {
                f.name = std::string(t.string(t.get(4, rid, 1)));
                for (uint32_t td = 1; td <= t.count(2); ++td) {
                    const uint32_t fb = t.get(2, td, 4);
                    const uint32_t fe = td == t.count(2) ? t.count(4) + 1 : t.get(2, td + 1, 4);
                    if (rid >= fb && rid < fe) { f.owner = std::string(t.string(t.get(2, td, 1))); break; }
                }
            } else if (tbl == 10u && rid && rid <= t.count(10)) {
                const uint32_t parent = t.get(10, rid, 0);
                const uint32_t ptag = parent & 7u;
                const uint32_t prid = parent >> 3;
                const uint32_t ptok = (ptag == 0 ? 0x02000000u : ptag == 1 ? 0x01000000u :
                                       ptag == 4 ? 0x1b000000u : 0u) | prid;
                f.owner = mi.type_name_from_token(ptok);
                f.name = std::string(t.string(t.get(10, rid, 1)));
            }
            fields.emplace(tok, std::move(f));
        };
        const auto resolve_type_tok = [&](uint32_t tok) {
            if (!types.count(tok)) types.emplace(tok, mi.type_name_from_token(tok));
        };

        for (const auto& [mtok, fn] : bodies) {
            (void)mtok;
            for (const auto& ins : fn.code) {
                const uint32_t op = ins.op;
                if (op == 0x28 || op == 0x6f || op == 0x73) resolve_call_tok(ins.operand);
                else if (op >= 0x7b && op <= 0x80) resolve_field_tok(ins.operand);
                else if (op == 0x71 || op == 0x74 || op == 0x75 || op == 0x81 || op == 0x8c ||
                         op == 0x8d || op == 0x8f || op == 0xa3 || op == 0xa4 || op == 0xfe15)
                    resolve_type_tok(ins.operand);
                else if (op == 0x72) {
                    if (!ustrings.count(ins.operand)) ustrings.emplace(ins.operand, mi.read_user_string(ins.operand));
                } else if (op == 0xd0 && ((ins.operand >> 24) == 1u || (ins.operand >> 24) == 2u || (ins.operand >> 24) == 27u)) {
                    resolve_type_tok(ins.operand);
                }
            }
        }
    };

    resolve_module_operands(li, false, out->linq_bodies, out->linq_refs, out->linq_fields, out->linq_types, out->linq_strings);
    resolve_module_operands(ci, true, out->core_bodies, out->core_refs, out->core_fields, out->core_types, out->core_strings);

    index.linq_setops = std::move(out);
    return index.linq_setops.get();
}

}  // namespace novaclr::vm

#endif  // NOVACLR_LINQ_SETOPS_BIND

// =============================================================================

#ifdef NOVACLR_LINQ_SETOPS_EXECUTE

    enum class LSValKind : uint8_t {
        Empty = 0, I32, I64, F64, Str, Pair, Obj, HostVal,
        RefSlot, RefField, RefIntElem, RefEntry, RefEntryField,
        RefElemArray, RefSpanElem, RefOutI32, RefOutBool,
        SpanViewVal, StrPtr, TypeHandle, FieldHandle
    };

    struct LSVal {
        LSValKind kind = LSValKind::Empty;
        linq_setops::Elem elem = linq_setops::Elem::Int;
        uint64_t u64 = 0;   // I32/I64/F64 bits, Obj id, Str id, Ref target id, Pair item0
        uint32_t aux = 0;   // Ref index/offset, Span offset, Pair item1, StrPtr byte offset
        uint32_t aux2 = 0;  // Span length, Ref field tag (0=HashCode,1=Next,2=Value), Span is_rva
        Value host{};       // HostVal payload
        std::string fname;  // RefField field name

        static LSVal empty() { return {}; }
        static LSVal i32(int32_t v) { LSVal x; x.kind = LSValKind::I32; x.u64 = static_cast<uint32_t>(v); return x; }
        static LSVal i64(uint64_t v) { LSVal x; x.kind = LSValKind::I64; x.u64 = v; return x; }
        static LSVal f64(double d) {
            LSVal x; x.kind = LSValKind::F64; std::memcpy(&x.u64, &d, sizeof(d)); return x;
        }
        static LSVal str(uint32_t id) { LSVal x; x.kind = LSValKind::Str; x.u64 = id; return x; }
        static LSVal obj(uint32_t id) { LSVal x; x.kind = LSValKind::Obj; x.u64 = id; return x; }
        static LSVal host_val(Value v) { LSVal x; x.kind = LSValKind::HostVal; x.host = v; return x; }
        static LSVal pair(linq_setops::Elem pe, uint32_t a, uint32_t b) {
            LSVal x; x.kind = LSValKind::Pair; x.elem = pe; x.u64 = a; x.aux = b; return x;
        }
        static LSVal default_for(linq_setops::Elem e) {
            if (e == linq_setops::Elem::Int) return i32(0);
            if (e == linq_setops::Elem::String) return str(0);
            return pair(e, 0, 0);
        }
        int32_t as_i32() const { return static_cast<int32_t>(static_cast<uint32_t>(u64)); }
        uint32_t as_u32() const { return static_cast<uint32_t>(u64); }
        double as_f64() const { double d = 0.0; std::memcpy(&d, &u64, sizeof(d)); return d; }
        bool is_truthy() const {
            if (kind == LSValKind::Empty) return false;
            if (kind == LSValKind::HostVal) return host.bits != 0;
            return u64 != 0;
        }
    };

    enum class LSObjKind : uint8_t {
        AppendPrepend1 = 1, AppendPrependN, Concat2, ConcatN, Distinct,
        Union2, UnionN, ExceptSm, IntersectSm, Zip2Sm, Zip3Sm,
        SingleLinkedNode, HashSet, IntArray, EntryArray, ElemArray, ObjArray,
        HostEnumerable, HostEnumerator, EqualityComparer, SegBuilder, ScratchBuf,
        ArrayPool, ExceptionObj
    };

    struct LSEntry {
        int32_t hash_code = 0;
        int32_t next = 0;
        LSVal value;
    };

    struct LSObject {
        LSObjKind kind = LSObjKind::ObjArray;
        linq_setops::Elem elem = linq_setops::Elem::Int;
        linq_setops::Elem elem2 = linq_setops::Elem::Int;
        linq_setops::Elem elem_res = linq_setops::Elem::Int;
        std::map<std::string, LSVal> fields;
        std::vector<int32_t> ints;
        std::vector<LSEntry> entries;
        std::vector<LSVal> elems;
        Value host_value{};
        // The deferred query captures a pointer to this site. The deque keeps
        // the slot stable across allocation, including reentrant callbacks.
        SequenceServiceSite host_query_site{};
        std::unique_ptr<linq::IntEnumerator> host_int_enum;
        uint32_t host_cursor_idx = 0;
        LSVal host_current{};
        bool host_disposed = false;
        bool host_started = false;
        uint32_t cmp_mode = 0; // 0=Default,1=WrappedDef,2=Ordinal,3=WrappedOrd,4=OrdIC,5=WrappedOrdIC,6=RandOrd,7=RandOrdIC
        uint32_t host_cmp_bits = 0;
        std::string exc_type;
        std::u16string exc_param;
        std::u16string exc_msg;
    };

    struct LSFrameRoots {
        std::vector<LSVal>* args = nullptr;
        std::vector<LSVal>* locals = nullptr;
        std::vector<LSVal>* stack = nullptr;
    };

    std::deque<LSObject> ls_objects_;
    std::vector<LSFrameRoots> ls_active_frames_;
    uint32_t ls_cmp_default_int_ = 0;
    uint32_t ls_cmp_default_str_ = 0;
    uint32_t ls_cmp_wrapped_def_ = 0;
    uint32_t ls_cmp_ordinal_ = 0;
    uint32_t ls_cmp_wrapped_ord_ = 0;
    uint32_t ls_cmp_ordinal_ic_ = 0;
    uint32_t ls_cmp_wrapped_ord_ic_ = 0;
    uint32_t ls_array_pool_ = 0;

    uint32_t ls_alloc(LSObjKind kind, linq_setops::Elem elem = linq_setops::Elem::Int,
                      linq_setops::Elem elem2 = linq_setops::Elem::Int,
                      linq_setops::Elem elem_res = linq_setops::Elem::Int) {
        if (ls_objects_.size() >= 131072u)
            throw ir::Error{7, 0, 0, "linked LINQ object limit"};
        ls_objects_.emplace_back();
        auto& o = ls_objects_.back();
        o.kind = kind;
        o.elem = elem;
        o.elem2 = elem2;
        o.elem_res = elem_res;
        return static_cast<uint32_t>(ls_objects_.size());
    }

    LSObject& ls_obj(uint32_t id, Location site) {
        if (!id || id > ls_objects_.size()) site.error(3, "invalid linked LINQ object handle");
        return ls_objects_[id - 1];
    }

    template <class AddFn>
    void ls_trace_roots(std::vector<uint32_t>& pending_objs, AddFn&& add_host,
                        std::vector<gc::Ref>& roots) {
        if (ls_objects_.empty()) return;
        std::vector<bool> seen(ls_objects_.size(), false);
        const auto visit_val = [&](const LSVal& v) {
            switch (v.kind) {
            case LSValKind::Str:
            case LSValKind::StrPtr:
                if (v.as_u32()) heap_.string_roots.append(v.as_u32(), roots);
                break;
            case LSValKind::Pair:
                if (v.elem == linq_setops::Elem::PairSS || v.elem == linq_setops::Elem::PairSI) {
                    if (v.as_u32()) heap_.string_roots.append(v.as_u32(), roots);
                }
                if (v.elem == linq_setops::Elem::PairSS || v.elem == linq_setops::Elem::PairIS) {
                    if (v.aux) heap_.string_roots.append(v.aux, roots);
                }
                break;
            case LSValKind::Obj:
            case LSValKind::RefField:
            case LSValKind::RefIntElem:
            case LSValKind::RefEntry:
            case LSValKind::RefEntryField:
            case LSValKind::RefElemArray:
            case LSValKind::RefSpanElem: {
                const uint32_t id = v.as_u32();
                if (id && id <= ls_objects_.size() && !seen[id - 1]) {
                    seen[id - 1] = true;
                    pending_objs.push_back(id);
                }
                break;
            }
            case LSValKind::SpanViewVal:
                if (!v.aux2) {
                    const uint32_t id = v.as_u32();
                    if (id && id <= ls_objects_.size() && !seen[id - 1]) {
                        seen[id - 1] = true;
                        pending_objs.push_back(id);
                    }
                }
                break;
            case LSValKind::HostVal:
                if (v.host.bits) add_host(v.host);
                break;
            default: break;
            }
        };
        for (const auto& fr : ls_active_frames_) {
            if (fr.args) for (const auto& v : *fr.args) visit_val(v);
            if (fr.locals) for (const auto& v : *fr.locals) visit_val(v);
            if (fr.stack) for (const auto& v : *fr.stack) visit_val(v);
        }
        size_t head = 0;
        while (head < pending_objs.size()) {
            const uint32_t id = pending_objs[head++];
            if (!id || id > ls_objects_.size()) continue;
            seen[id - 1] = true;
            const auto& o = ls_objects_[id - 1];
            for (const auto& [fn, fv] : o.fields) { (void)fn; visit_val(fv); }
            for (const auto& ev : o.elems) visit_val(ev);
            for (const auto& en : o.entries) visit_val(en.value);
            visit_val(o.host_current);
            if (o.host_value.bits) add_host(o.host_value);
        }
    }

    uint32_t ls_ensure_cmp(uint32_t& slot_id, uint32_t mode, linq_setops::Elem e, uint32_t host_bits = 0) {
        if (!slot_id) {
            slot_id = ls_alloc(LSObjKind::EqualityComparer, e);
            ls_objects_[slot_id - 1].cmp_mode = mode;
            ls_objects_[slot_id - 1].host_cmp_bits = host_bits;
        }
        return slot_id;
    }

    Value ls_make_host_tuple(linq_setops::Elem pe, uint32_t a, uint32_t b, Location site) {
        TupleData items{};
        items[0] = static_cast<int32_t>(a);
        items[1] = static_cast<int32_t>(b);
        const uint32_t tag = pe == linq_setops::Elem::PairII ? 2u :
                             pe == linq_setops::Elem::PairSS ? linq_setops::tuple_ss.token :
                             pe == linq_setops::Elem::PairIS ? linq_setops::tuple_is.token :
                             linq_setops::tuple_si.token;
        return make_value_tuple(items, site, tag);
    }

    LSVal ls_from_host_elem(Value v, linq_setops::Elem e, Location site) {
        if (e == linq_setops::Elem::Int) return LSVal::i32(v.integer());
        if (e == linq_setops::Elem::String) return LSVal::str(v.kind == Kind::Null ? 0u : v.bits);
        const auto items = tuple_data(v, site);
        return LSVal::pair(e, static_cast<uint32_t>(items[0]), static_cast<uint32_t>(items[1]));
    }

    Value ls_to_host_elem(const LSVal& v, linq_setops::Elem e, Location site) {
        if (e == linq_setops::Elem::Int) return Value::number(v.as_i32());
        if (e == linq_setops::Elem::String) return {v.as_u32(), Kind::String};
        return ls_make_host_tuple(e, v.as_u32(), v.aux, site);
    }

    LSVal ls_wrap_host_sequence(Value v, linq_setops::Elem e, Location site) {
        if (!v.bits || v.kind == Kind::Null) return LSVal::obj(0);
        if ((v.kind == Kind::IntEnumerable || v.kind == Kind::IoRecord) &&
            (v.bits & linq_setops::handle_bit)) {
            return LSVal::obj(v.bits & ~linq_setops::handle_bit);
        }
        const uint32_t id = ls_alloc(LSObjKind::HostEnumerable, e);
        ls_objects_[id - 1].host_value = v;
        (void)site;
        return LSVal::obj(id);
    }

    Value ls_unwrap_sequence(const LSVal& v, linq_setops::Elem e, Location site) {
        const uint32_t id = v.as_u32();
        if (!id) return {0, Kind::Null};
        const auto& o = ls_obj(id, site);
        if (o.kind == LSObjKind::HostEnumerable) return o.host_value;
        if (o.kind == LSObjKind::ElemArray) {
            // Convert ElemArray (e.g. Array.Empty<T>() from Distinct on empty array) to host array
            if (e == linq_setops::Elem::Int) {
                if (o.elems.empty()) return {storage_.empty_array(), Kind::Array};
                const auto arr = storage_.array(static_cast<int32_t>(o.elems.size()));
                for (size_t i = 0; i < o.elems.size(); ++i)
                    storage_.set_element(arr, static_cast<int32_t>(i), o.elems[i].as_i32());
                return {arr, Kind::Array};
            }
            if (e == linq_setops::Elem::String) {
                const auto arr = strings_.new_array(static_cast<int32_t>(o.elems.size()));
                for (size_t i = 0; i < o.elems.size(); ++i)
                    strings_.set_element(arr, static_cast<int32_t>(i), o.elems[i].as_u32());
                return {arr, Kind::StringArray};
            }
        }
        const Type seq_t = linq_setops::elem_seq_type(e);
        return {id | linq_setops::handle_bit, seq_t.kind, seq_t.token};
    }

    LSVal ls_wrap_comparer(Value v, linq_setops::Elem e) {
        if (!v.bits || v.kind == Kind::Null) return LSVal::obj(0);
        if (e == linq_setops::Elem::String && v.kind == Kind::StringComparer) {
            if (v.bits == 5u) return LSVal::obj(ls_ensure_cmp(ls_cmp_ordinal_, 2, e, 5u));
            if (v.bits == 6u) return LSVal::obj(ls_ensure_cmp(ls_cmp_ordinal_ic_, 4, e, 6u));
            const uint32_t id = ls_alloc(LSObjKind::EqualityComparer, e);
            ls_objects_[id - 1].cmp_mode = 8u;
            ls_objects_[id - 1].host_cmp_bits = v.bits;
            return LSVal::obj(id);
        }
        if (e == linq_setops::Elem::Int && v.kind == Kind::IntComparer) {
            return LSVal::obj(ls_ensure_cmp(ls_cmp_default_int_, 0, e));
        }
        return LSVal::obj(0);
    }

    bool ls_is_host_collection(const LSObject& o) const {
        if (o.kind == LSObjKind::ElemArray || o.kind == LSObjKind::HashSet) return true;
        if (o.kind != LSObjKind::HostEnumerable) return false;
        const auto k = o.host_value.kind;
        return k == Kind::Array || k == Kind::IntList || k == Kind::StringArray ||
               k == Kind::TextList || k == Kind::StringList;
    }

    bool ls_is_host_list(const LSObject& o) const {
        if (o.kind == LSObjKind::ElemArray) return true;
        if (o.kind != LSObjKind::HostEnumerable) return false;
        const auto k = o.host_value.kind;
        if (k == Kind::StringList) return o.host_value.index != network_option::header_group;
        return k == Kind::Array || k == Kind::IntList || k == Kind::StringArray || k == Kind::TextList;
    }

    int32_t ls_host_collection_count(const LSObject& o, Location site) const {
        if (o.kind == LSObjKind::ElemArray) return static_cast<int32_t>(o.elems.size());
        const auto& hv = o.host_value;
        if (hv.kind == Kind::Array) return storage_.length(hv.bits);
        if (hv.kind == Kind::IntList || hv.kind == Kind::TextList) return int_lists_.length(hv.bits);
        if (hv.kind == Kind::StringArray) return strings_.array_length(hv.bits);
        if (hv.kind == Kind::StringList && hv.index != network_option::header_group)
            return strings_.array_length(hv.bits);
        site.error(3, "unsupported collection count receiver");
    }

    LSVal ls_host_list_item(const LSObject& o, int32_t index, Location site) const {
        if (o.kind == LSObjKind::ElemArray) {
            if (index < 0 || static_cast<size_t>(index) >= o.elems.size())
                site.error(6, "System.IndexOutOfRangeException");
            return o.elems[static_cast<size_t>(index)];
        }
        const auto& hv = o.host_value;
        if (hv.kind == Kind::Array) return LSVal::i32(storage_.element(hv.bits, index));
        if (hv.kind == Kind::IntList) return LSVal::i32(int_lists_.item(hv.bits, index));
        if (hv.kind == Kind::StringArray) return LSVal::str(strings_.element(hv.bits, index));
        if (hv.kind == Kind::TextList) {
            const auto& data = int_lists_.items(hv.bits, 14);
            const auto words = closed_list_words(14);
            uint64_t s = 0;
            if (words == 2) std::memcpy(&s, data.data() + static_cast<size_t>(index) * words, sizeof(s));
            else s = static_cast<uint32_t>(data[static_cast<size_t>(index)]);
            return LSVal::str(static_cast<uint32_t>(s));
        }
        if (hv.kind == Kind::StringList && hv.index != network_option::header_group)
            return LSVal::str(strings_.element(hv.bits, index));
        site.error(3, "unsupported list indexer receiver");
    }

    bool ls_is_iterator(LSObjKind k) const {
        return k == LSObjKind::AppendPrepend1 || k == LSObjKind::AppendPrependN ||
               k == LSObjKind::Concat2 || k == LSObjKind::ConcatN ||
               k == LSObjKind::Distinct || k == LSObjKind::Union2 || k == LSObjKind::UnionN;
    }

    // Core unified IL interpreter for .NET 10.0.14 System.Linq.dll + CoreLib HashSet<T>.
    struct LSExecCtx {
        const LinkedLinqSetOps& graph;
        Location site;
        bool suppress_audit = false;
    };

    void ls_emit_edge(const LSExecCtx& ctx, const Image& from, const Method& caller, uint32_t il,
                      uint32_t operand, const Image& to, const Method& callee, const char* ev) {
#ifdef NOVACLR_BCL_AUDIT
        if (ctx.suppress_audit) return;
        priority_linked(from.sha256.data(), caller.token, il, operand,
                        to.sha256.data(), callee.token,
                        callee.type.c_str(), callee.name.c_str(), ev);
#else
        (void)ctx; (void)from; (void)caller; (void)il; (void)operand; (void)to; (void)callee; (void)ev;
#endif
    }

    const Method& ls_service_method(const LinkedLinqSetOps& g, const std::string& key, Location site) {
        const auto it = g.service_tokens.find(key);
        if (it == g.service_tokens.end()) site.error(5, "missing CoreLib service metadata token");
        return g.core->image.methods.at((it->second & 0xffffffu) - 1);
    }

    LSVal ls_read_ref(const LSVal& ref, Location site) {
        switch (ref.kind) {
        case LSValKind::RefSlot:
            return *reinterpret_cast<const LSVal*>(static_cast<uintptr_t>(ref.u64));
        case LSValKind::RefField: {
            const auto& o = ls_obj(ref.as_u32(), site);
            const auto it = o.fields.find(ref.fname);
            return it == o.fields.end() ? LSVal::empty() : it->second;
        }
        case LSValKind::RefIntElem: {
            const auto& o = ls_obj(ref.as_u32(), site);
            return LSVal::i32(o.ints.at(ref.aux));
        }
        case LSValKind::RefElemArray:
        case LSValKind::RefSpanElem: {
            const auto& o = ls_obj(ref.as_u32(), site);
            return o.elems.at(ref.aux);
        }
        case LSValKind::RefEntryField: {
            const auto& o = ls_obj(ref.as_u32(), site);
            const auto& e = o.entries.at(ref.aux);
            if (ref.aux2 == 0) return LSVal::i32(e.hash_code);
            if (ref.aux2 == 1) return LSVal::i32(e.next);
            return e.value;
        }
        case LSValKind::RefOutI32:
        case LSValKind::RefOutBool: {
            auto* ptr = reinterpret_cast<int32_t*>(static_cast<uintptr_t>(ref.u64));
            return LSVal::i32(*ptr);
        }
        default: site.error(3, "invalid linked LINQ indirect read");
        }
    }

    void ls_write_ref(const LSVal& ref, const LSVal& val, Location site) {
        switch (ref.kind) {
        case LSValKind::RefSlot:
            *reinterpret_cast<LSVal*>(static_cast<uintptr_t>(ref.u64)) = val;
            return;
        case LSValKind::RefField: ls_obj(ref.as_u32(), site).fields[ref.fname] = val; return;
        case LSValKind::RefIntElem: ls_obj(ref.as_u32(), site).ints.at(ref.aux) = val.as_i32(); return;
        case LSValKind::RefElemArray:
        case LSValKind::RefSpanElem: ls_obj(ref.as_u32(), site).elems.at(ref.aux) = val; return;
        case LSValKind::RefEntryField: {
            auto& e = ls_obj(ref.as_u32(), site).entries.at(ref.aux);
            if (ref.aux2 == 0) e.hash_code = val.as_i32();
            else if (ref.aux2 == 1) e.next = val.as_i32();
            else e.value = val;
            return;
        }
        case LSValKind::RefOutI32:
        case LSValKind::RefOutBool: {
            auto* ptr = reinterpret_cast<int32_t*>(static_cast<uintptr_t>(ref.u64));
            *ptr = val.as_i32();
            return;
        }
        default: site.error(3, "invalid linked LINQ indirect write");
        }
    }

    [[noreturn]] void ls_throw_managed(const LSExecCtx& ctx, const Image& img, const Method& m, uint32_t il,
                                       const std::string& exc_type, const std::u16string& param,
                                       const std::u16string& msg) {
        ls_emit_edge(ctx, img, m, il, 0u, img, m, "throw");
        ir::Error err{6, m.token, il, exc_type.c_str(), &img,
                      ctx.site.image ? ctx.site.image : plan_.image, ctx.site.token, ctx.site.il};
        const auto id = exception_id(err.reason, ctx.site);
        auto& record = exception_types_.at(id - 1);
        if (!msg.empty()) {
            record.arity = param.empty() ? 1 : 2;
            record.original = strings_.create(msg);
        }
        if (!param.empty()) record.parameter = strings_.create(param);
        record.message = param.empty() ? (record.original ? record.original : record.message)
                                       : exception_text(strings_, err.reason, record.original, record.parameter);
        throw select(Raised{err, id});
    }

    uint32_t ls_resolve_virtual(const LinkedLinqSetOps& g, LSObjKind ok, const std::string& mname,
                                uint32_t pcnt) const {
        switch (ok) {
        case LSObjKind::AppendPrepend1:
            if (mname == "Clone") return g.m_ap1_clone;
            if (mname == "MoveNext") return g.m_ap1_move;
            if (mname == "Append") return g.m_ap1_append;
            if (mname == "Prepend") return g.m_ap1_prepend;
            if (mname == "ToArray") return g.m_ap1_to_arr;
            if (mname == "GetCount") return g.m_ap1_get_count;
            if (mname == "TryGetFirst") return g.m_ap1_try_first;
            if (mname == "TryGetLast") return g.m_ap1_try_last;
            if (mname == "Dispose") return g.m_ap_dispose;
            if (mname == "GetEnumerator") return g.m_iter_get_enum;
            if (mname == "get_Current") return g.m_iter_current;
            break;
        case LSObjKind::AppendPrependN:
            if (mname == "Clone") return g.m_apn_clone;
            if (mname == "MoveNext") return g.m_apn_move;
            if (mname == "Append") return g.m_apn_append;
            if (mname == "Prepend") return g.m_apn_prepend;
            if (mname == "ToArray") return g.m_apn_to_arr;
            if (mname == "GetCount") return g.m_apn_get_count;
            if (mname == "TryGetFirst") return g.m_iter_try_first;
            if (mname == "TryGetLast") return g.m_iter_try_last;
            if (mname == "Dispose") return g.m_ap_dispose;
            if (mname == "GetEnumerator") return g.m_iter_get_enum;
            if (mname == "get_Current") return g.m_iter_current;
            break;
        case LSObjKind::Concat2:
            if (mname == "Clone") return g.m_cat2_clone;
            if (mname == "MoveNext") return g.m_cat_move;
            if (mname == "Concat") return g.m_cat2_concat;
            if (mname == "GetEnumerable") return g.m_cat2_get_enum;
            if (mname == "GetCount") return g.m_cat2_get_count;
            if (mname == "ToArray") return g.m_cat2_to_arr;
            if (mname == "TryGetFirst") return g.m_cat2_try_first;
            if (mname == "TryGetLast") return g.m_cat2_try_last;
            if (mname == "Dispose") return g.m_cat_dispose;
            if (mname == "GetEnumerator") return g.m_iter_get_enum;
            if (mname == "get_Current") return g.m_iter_current;
            break;
        case LSObjKind::ConcatN:
            if (mname == "Clone") return g.m_catn_clone;
            if (mname == "MoveNext") return g.m_cat_move;
            if (mname == "Concat") return g.m_catn_concat;
            if (mname == "GetEnumerable") return g.m_catn_get_enum;
            if (mname == "GetCount") return g.m_catn_get_count;
            if (mname == "ToArray") return g.m_catn_to_arr;
            if (mname == "TryGetFirst") return g.m_catn_try_first;
            if (mname == "TryGetLast") return g.m_catn_try_last;
            if (mname == "get_PreviousN") return g.m_catn_prev;
            if (mname == "Dispose") return g.m_cat_dispose;
            if (mname == "GetEnumerator") return g.m_iter_get_enum;
            if (mname == "get_Current") return g.m_iter_current;
            break;
        case LSObjKind::Distinct:
            if (mname == "Clone") return g.m_dist_clone;
            if (mname == "MoveNext") return g.m_dist_move;
            if (mname == "Dispose") return g.m_dist_dispose;
            if (mname == "ToArray") return g.m_dist_to_arr;
            if (mname == "GetCount") return g.m_dist_get_count;
            if (mname == "TryGetFirst") return g.m_dist_try_first;
            if (mname == "TryGetLast") return g.m_iter_try_last;
            if (mname == "GetEnumerator") return g.m_iter_get_enum;
            if (mname == "get_Current") return g.m_iter_current;
            break;
        case LSObjKind::Union2:
            if (mname == "Clone") return g.m_uni2_clone;
            if (mname == "MoveNext") return g.m_uni_move;
            if (mname == "Dispose") return g.m_uni_dispose;
            if (mname == "GetEnumerable") return g.m_uni2_get_enum;
            if (mname == "Union") return g.m_uni2_union;
            if (mname == "ToArray") return g.m_uni_to_arr;
            if (mname == "GetCount") return g.m_uni_get_count;
            if (mname == "TryGetFirst") return g.m_uni_try_first;
            if (mname == "TryGetLast") return g.m_iter_try_last;
            if (mname == "GetEnumerator") return g.m_iter_get_enum;
            if (mname == "get_Current") return g.m_iter_current;
            break;
        case LSObjKind::UnionN:
            if (mname == "Clone") return g.m_unin_clone;
            if (mname == "MoveNext") return g.m_uni_move;
            if (mname == "Dispose") return g.m_uni_dispose;
            if (mname == "GetEnumerable") return g.m_unin_get_enum;
            if (mname == "Union") return g.m_unin_union;
            if (mname == "ToArray") return g.m_uni_to_arr;
            if (mname == "GetCount") return g.m_uni_get_count;
            if (mname == "TryGetFirst") return g.m_uni_try_first;
            if (mname == "TryGetLast") return g.m_iter_try_last;
            if (mname == "GetEnumerator") return g.m_iter_get_enum;
            if (mname == "get_Current") return g.m_iter_current;
            break;
        case LSObjKind::ExceptSm:
            if (mname == "GetEnumerator") return g.m_exc_get_enum;
            if (mname == "MoveNext") return g.m_exc_move;
            if (mname == "get_Current") return g.m_exc_cur;
            if (mname == "Dispose") return g.m_exc_dispose;
            break;
        case LSObjKind::IntersectSm:
            if (mname == "GetEnumerator") return g.m_int_get_enum;
            if (mname == "MoveNext") return g.m_int_move;
            if (mname == "get_Current") return g.m_int_cur;
            if (mname == "Dispose") return g.m_int_dispose;
            break;
        case LSObjKind::Zip2Sm:
            if (mname == "GetEnumerator") return g.m_zip2_get_enum;
            if (mname == "MoveNext") return g.m_zip2_move;
            if (mname == "get_Current") return g.m_zip2_cur;
            if (mname == "Dispose") return g.m_zip2_dispose;
            break;
        case LSObjKind::Zip3Sm:
            if (mname == "GetEnumerator") return g.m_zip3_get_enum;
            if (mname == "MoveNext") return g.m_zip3_move;
            if (mname == "get_Current") return g.m_zip3_cur;
            if (mname == "Dispose") return g.m_zip3_dispose;
            break;
        case LSObjKind::SingleLinkedNode:
            if (mname == "get_Item") return g.m_node_item;
            if (mname == "get_Linked") return g.m_node_linked;
            if (mname == "Add") return g.m_node_add;
            if (mname == "GetNode") return g.m_node_get;
            if (mname == "ToArray") return g.m_node_to_arr;
            break;
        default: break;
        }
        (void)pcnt;
        return 0;
    }

    LSVal ls_host_enumerator_open(const LSExecCtx& ctx, const Image& img, const Method& caller,
                                  const Instruction& ins, uint32_t src_id) {
        const auto& src = ls_obj(src_id, ctx.site);
        const auto e = src.elem;
        const auto hv = src.host_value;
        if (src.kind == LSObjKind::ElemArray) {
            const uint32_t eid = ls_alloc(LSObjKind::HostEnumerator, e);
            ls_objects_[eid - 1].fields["__arr"] = LSVal::obj(src_id);
            ls_objects_[eid - 1].host_cursor_idx = 0;
            return LSVal::obj(eid);
        }
        if (hv.kind == Kind::Object) {
            const auto owner = storage_.type(hv.bits);
            const auto it = plan_.overrides.find(owner);
            if (it == plan_.overrides.end() || !it->second.count(0))
                ctx.site.error(3, "unbound local sequence cursor");
            const uint32_t open_tok = it->second.at(0);
            SequenceServiceSite svc{&img, &caller, &ins};
            Storage::CallbackRoot root(storage_, hv.bits);
            const Value cur = sequence_callback(open_tok, {hv}, ctx.site, ctx.suppress_audit ? nullptr : &svc);
            const uint32_t eid = ls_alloc(LSObjKind::HostEnumerator, e);
            ls_objects_[eid - 1].host_value = cur;
            return LSVal::obj(eid);
        }
        if (hv.kind == Kind::IntEnumerable && !(hv.bits & linq_setops::handle_bit)) {
            const uint32_t eid = ls_alloc(LSObjKind::HostEnumerator, linq_setops::Elem::Int);
            auto& cursor = ls_objects_[eid - 1];
            cursor.host_query_site = ctx.suppress_audit ? SequenceServiceSite{} :
                                                        SequenceServiceSite{&img, &caller, &ins};
            auto q = sequence_query(hv, ctx.site, &cursor.host_query_site);
            cursor.host_int_enum = q.enumerate();
            cursor.host_value = hv;
            return LSVal::obj(eid);
        }
        const uint32_t eid = ls_alloc(LSObjKind::HostEnumerator, e);
        ls_objects_[eid - 1].host_value = hv;
        ls_objects_[eid - 1].host_cursor_idx = 0;
        return LSVal::obj(eid);
    }

    LSVal ls_host_enumerator_move(const LSExecCtx& ctx, const Image& img, const Method& caller,
                                  const Instruction& ins, uint32_t eid) {
        auto& o = ls_obj(eid, ctx.site);
        if (o.host_disposed) return LSVal::i32(0);
        if (o.host_int_enum) {
            o.host_query_site = ctx.suppress_audit ? SequenceServiceSite{} :
                                                     SequenceServiceSite{&img, &caller, &ins};
            const bool more = o.host_int_enum->move_next();
            if (more) o.host_current = LSVal::i32(o.host_int_enum->current());
            return LSVal::i32(more ? 1 : 0);
        }
        const auto arr_it = o.fields.find("__arr");
        if (arr_it != o.fields.end() && arr_it->second.as_u32()) {
            const auto& arr = ls_obj(arr_it->second.as_u32(), ctx.site);
            if (o.host_cursor_idx >= arr.elems.size()) return LSVal::i32(0);
            o.host_current = arr.elems[o.host_cursor_idx++];
            return LSVal::i32(1);
        }
        const auto hv = o.host_value;
        if (hv.kind == Kind::Object) {
            const auto owner = storage_.type(hv.bits);
            const auto it = plan_.overrides.find(owner);
            if (it == plan_.overrides.end() || !it->second.count(1))
                ctx.site.error(3, "unbound cursor MoveNext");
            const uint32_t move_tok = it->second.at(1);
            SequenceServiceSite svc{&img, &caller, &ins};
            Storage::CallbackRoot root(storage_, hv.bits);
            const Value res = sequence_callback(move_tok, {hv}, ctx.site, ctx.suppress_audit ? nullptr : &svc);
            return LSVal::i32(res.integer() ? 1 : 0);
        }
        if (hv.kind == Kind::Array) {
            const uint32_t len = static_cast<uint32_t>(storage_.length(hv.bits));
            if (o.host_cursor_idx >= len) return LSVal::i32(0);
            o.host_current = LSVal::i32(storage_.element(hv.bits, static_cast<int32_t>(o.host_cursor_idx++)));
            return LSVal::i32(1);
        }
        if (hv.kind == Kind::IntList) {
            const uint32_t len = static_cast<uint32_t>(int_lists_.length(hv.bits));
            if (o.host_cursor_idx >= len) return LSVal::i32(0);
            o.host_current = LSVal::i32(int_lists_.item(hv.bits, static_cast<int32_t>(o.host_cursor_idx++)));
            return LSVal::i32(1);
        }
        if (hv.kind == Kind::StringArray) {
            const uint32_t len = static_cast<uint32_t>(strings_.array_length(hv.bits));
            if (o.host_cursor_idx >= len) return LSVal::i32(0);
            o.host_current = LSVal::str(strings_.element(hv.bits, static_cast<int32_t>(o.host_cursor_idx++)));
            return LSVal::i32(1);
        }
        if (hv.kind == Kind::TextList) {
            const uint32_t len = static_cast<uint32_t>(int_lists_.length(hv.bits));
            if (o.host_cursor_idx >= len) return LSVal::i32(0);
            const auto& data = int_lists_.items(hv.bits, 14);
            const auto words = closed_list_words(14);
            uint64_t s = 0;
            const size_t idx = o.host_cursor_idx++;
            if (words == 2) std::memcpy(&s, data.data() + idx * words, sizeof(s));
            else s = static_cast<uint32_t>(data[idx]);
            o.host_current = LSVal::str(static_cast<uint32_t>(s));
            return LSVal::i32(1);
        }
        if (hv.kind == Kind::StringList && hv.index != network_option::header_group) {
            const uint32_t len = static_cast<uint32_t>(strings_.array_length(hv.bits));
            if (o.host_cursor_idx >= len) return LSVal::i32(0);
            o.host_current = LSVal::str(strings_.element(hv.bits, static_cast<int32_t>(o.host_cursor_idx++)));
            return LSVal::i32(1);
        }
        ctx.site.error(3, "unsupported host enumerator MoveNext");
    }

    LSVal ls_host_enumerator_current(const LSExecCtx& ctx, const Image& img, const Method& caller,
                                     const Instruction& ins, uint32_t eid) {
        const auto& o = ls_obj(eid, ctx.site);
        const auto hv = o.host_value;
        if (hv.kind == Kind::Object) {
            const auto owner = storage_.type(hv.bits);
            const auto it = plan_.overrides.find(owner);
            if (it == plan_.overrides.end() || !it->second.count(2))
                ctx.site.error(3, "unbound cursor get_Current");
            const uint32_t cur_tok = it->second.at(2);
            SequenceServiceSite svc{&img, &caller, &ins};
            Storage::CallbackRoot root(storage_, hv.bits);
            const Value res = sequence_callback(cur_tok, {hv}, ctx.site, ctx.suppress_audit ? nullptr : &svc);
            return ls_from_host_elem(res, o.elem, ctx.site);
        }
        return o.host_current;
    }

    void ls_host_enumerator_dispose(const LSExecCtx& ctx, const Image& img, const Method& caller,
                                    const Instruction& ins, uint32_t eid) {
        auto& o = ls_obj(eid, ctx.site);
        if (o.host_int_enum) {
            o.host_query_site = ctx.suppress_audit ? SequenceServiceSite{} :
                                                     SequenceServiceSite{&img, &caller, &ins};
            o.host_int_enum->dispose();
            o.host_int_enum.reset();
        }
        const auto hv = o.host_value;
        if (hv.kind == Kind::Object && !o.host_disposed) {
            o.host_disposed = true;
            const auto owner = storage_.type(hv.bits);
            const auto it = plan_.overrides.find(owner);
            if (it != plan_.overrides.end() && it->second.count(3)) {
                const uint32_t disp_tok = it->second.at(3);
                SequenceServiceSite svc{&img, &caller, &ins};
                Storage::CallbackRoot root(storage_, hv.bits);
                sequence_callback(disp_tok, {hv}, ctx.site, ctx.suppress_audit ? nullptr : &svc);
            }
            o.host_value = {};
            o.host_current = {};
            return;
        }
        o.host_disposed = true;
        o.fields.clear();
        o.host_value = {};
        o.host_current = {};
    }

    LSVal ls_run_body(const LSExecCtx& ctx, bool in_core, uint32_t method_tok,
                      linq_setops::Elem t_elem, linq_setops::Elem t_elem2, linq_setops::Elem t_elem_res,
                      std::vector<LSVal> args, uint32_t depth) {
        if (!depth) ctx.site.error(7, "linked LINQ IL call depth limit");
        const auto& g = ctx.graph;
        const auto& mod = in_core ? *g.core : *g.linq;
        const auto& fn = (in_core ? g.core_bodies : g.linq_bodies).at(method_tok);
        const auto& method = *fn.method;
        const auto& refs = in_core ? g.core_refs : g.linq_refs;
        const auto& fields = in_core ? g.core_fields : g.linq_fields;
        const auto& types = in_core ? g.core_types : g.linq_types;
        const auto& ustrings = in_core ? g.core_strings : g.linq_strings;

        std::vector<LSVal> locals(method.local_count);
        std::vector<LSVal> stack;
        stack.reserve(method.max_stack + 4);

        struct ActiveFrameGuard {
            std::vector<LSFrameRoots>& vec;
            ActiveFrameGuard(std::vector<LSFrameRoots>& v, std::vector<LSVal>* a,
                             std::vector<LSVal>* l, std::vector<LSVal>* s) : vec(v) {
                vec.push_back({a, l, s});
            }
            ~ActiveFrameGuard() { vec.pop_back(); }
        } frame_guard(ls_active_frames_, &args, &locals, &stack);

        const auto pop = [&]() -> LSVal {
            if (stack.empty()) ctx.site.error(3, "linked LINQ stack underflow");
            auto v = std::move(stack.back());
            stack.pop_back();
            return v;
        };

        // Call a decoded method in Linq or CoreLib with paired enter / return / unwind audit events.
        const auto call_decoded = [&](const Instruction& ins, bool target_core, uint32_t target_tok,
                                      linq_setops::Elem e1, linq_setops::Elem e2, linq_setops::Elem er,
                                      std::vector<LSVal> cargs) -> LSVal {
            const auto& tmod = target_core ? *g.core : *g.linq;
            const auto& tmethod = tmod.image.methods.at((target_tok & 0xffffffu) - 1);
            const uint32_t il = ins.constraint ? ins.il + 6 : ins.il;
            // CoreLib 06xxxxxx interface calls (IEnumerator::MoveNext / IDisposable::Dispose)
            // targeting a System.Linq.dll iterator emit a CoreLib service event (linked_events.py rule).
            const bool cross_local_iface = in_core && !target_core && (ins.operand >> 24) == 6u;
            if (cross_local_iface) {
                const auto& svc_m = mod.image.methods.at((ins.operand & 0xffffffu) - 1);
                ls_emit_edge(ctx, mod.image, method, il, ins.operand, mod.image, svc_m, "service");
                LSExecCtx inner = ctx;
                inner.suppress_audit = true;
                try {
                    return ls_run_body(inner, target_core, target_tok, e1, e2, er, std::move(cargs), depth - 1);
                } catch (...) {
                    ls_emit_edge(ctx, mod.image, method, il, 0u, mod.image, method, "throw");
                    throw;
                }
            }
            ls_emit_edge(ctx, mod.image, method, il, ins.operand, tmod.image, tmethod, "enter");
            try {
                LSVal r = ls_run_body(ctx, target_core, target_tok, e1, e2, er, std::move(cargs), depth - 1);
                ls_emit_edge(ctx, mod.image, method, il, ins.operand, tmod.image, tmethod, "return");
                return r;
            } catch (...) {
                ls_emit_edge(ctx, mod.image, method, il, ins.operand, tmod.image, tmethod, "unwind");
                throw;
            }
        };

        const auto emit_svc = [&](const Instruction& ins, const std::string& svc_key) {
            const uint32_t il = ins.constraint ? ins.il + 6 : ins.il;
            // Local MethodDefs identify the exact overload, including array
            // copies with explicit source and target offsets.
            const auto& sm = in_core && (ins.operand >> 24) == 6u
                ? mod.image.methods.at((ins.operand & 0xffffffu) - 1)
                : ls_service_method(g, svc_key, ctx.site);
            ls_emit_edge(ctx, mod.image, method, il, ins.operand, g.core->image, sm, "service");
        };

        // Nested EH execution state
        bool eh_leaving = false;
        bool eh_unwinding = false;
        uint32_t eh_target = 0;
        std::exception_ptr pending_exc;
        std::vector<uint32_t> eh_queue;
        size_t eh_pos = 0;

        uint32_t pc = 0;
        while (pc < fn.code.size()) {
            if (!remaining_) ctx.site.error(7, "execution step budget exhausted");
            --remaining_;
            const uint32_t cur_pc = pc;
            const auto& ins = fn.code[pc++];
            const uint32_t op = ins.op;

            try {
                switch (op) {
                case 0x00: break; // nop
                case 0x02: case 0x03: case 0x04: case 0x05: stack.push_back(args.at(op - 0x02)); break;
                case 0x0e: case 0xfe09: stack.push_back(args.at(ins.operand)); break;
                case 0x0f: case 0xfe0a: {
                    LSVal r; r.kind = LSValKind::RefSlot;
                    r.u64 = reinterpret_cast<uintptr_t>(&args.at(ins.operand));
                    stack.push_back(std::move(r));
                    break;
                }
                case 0x10: case 0xfe0b: args.at(ins.operand) = pop(); break;
                case 0x06: case 0x07: case 0x08: case 0x09: stack.push_back(locals.at(op - 0x06)); break;
                case 0x11: case 0xfe0c: stack.push_back(locals.at(ins.operand)); break;
                case 0x12: case 0xfe0d: {
                    LSVal r; r.kind = LSValKind::RefSlot;
                    r.u64 = reinterpret_cast<uintptr_t>(&locals.at(ins.operand));
                    stack.push_back(std::move(r));
                    break;
                }
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: locals.at(op - 0x0a) = pop(); break;
                case 0x13: case 0xfe0e: locals.at(ins.operand) = pop(); break;
                case 0x14: stack.push_back(LSVal::obj(0)); break;
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
                case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                    stack.push_back(LSVal::i32(static_cast<int32_t>(op) - 0x16));
                    break;
                case 0x1f: case 0x20: stack.push_back(LSVal::i32(static_cast<int32_t>(ins.operand))); break;
                case 0x21: stack.push_back(LSVal::i64(ins.wide)); break;
                case 0x25: {
                    if (stack.empty()) ctx.site.error(3, "dup underflow");
                    stack.push_back(stack.back());
                    break;
                }
                case 0x26: (void)pop(); break;
                case 0x2a: // ret
                    return stack.empty() ? LSVal::empty() : pop();
                case 0x2b: case 0x38: pc = ins.target; break;
                case 0x2c: case 0x39: if (!pop().is_truthy()) pc = ins.target; break;
                case 0x2d: case 0x3a: if (pop().is_truthy()) pc = ins.target; break;
                case 0x2e: case 0x3b: {
                    const auto b = pop(), a = pop();
                    if (a.u64 == b.u64) pc = ins.target;
                    break;
                }
                case 0x33: case 0x40: {
                    const auto b = pop(), a = pop();
                    if (a.u64 != b.u64) pc = ins.target;
                    break;
                }
                case 0x2f: case 0x3c: {
                    const auto b = pop(), a = pop();
                    const bool ok = (a.kind == LSValKind::I64 || b.kind == LSValKind::I64)
                        ? static_cast<int64_t>(a.u64) >= static_cast<int64_t>(b.u64)
                        : a.as_i32() >= b.as_i32();
                    if (ok) pc = ins.target;
                    break;
                }
                case 0x30: case 0x3d: {
                    const auto b = pop(), a = pop();
                    const bool ok = (a.kind == LSValKind::I64 || b.kind == LSValKind::I64)
                        ? static_cast<int64_t>(a.u64) > static_cast<int64_t>(b.u64)
                        : a.as_i32() > b.as_i32();
                    if (ok) pc = ins.target;
                    break;
                }
                case 0x31: case 0x3e: {
                    const auto b = pop(), a = pop();
                    const bool ok = (a.kind == LSValKind::I64 || b.kind == LSValKind::I64)
                        ? static_cast<int64_t>(a.u64) <= static_cast<int64_t>(b.u64)
                        : a.as_i32() <= b.as_i32();
                    if (ok) pc = ins.target;
                    break;
                }
                case 0x32: case 0x3f: {
                    const auto b = pop(), a = pop();
                    const bool ok = (a.kind == LSValKind::I64 || b.kind == LSValKind::I64)
                        ? static_cast<int64_t>(a.u64) < static_cast<int64_t>(b.u64)
                        : a.as_i32() < b.as_i32();
                    if (ok) pc = ins.target;
                    break;
                }
                case 0x34: case 0x41: {
                    const auto b = pop(), a = pop();
                    if (a.as_u32() >= b.as_u32()) pc = ins.target;
                    break;
                }
                case 0x35: case 0x42: {
                    const auto b = pop(), a = pop();
                    if (a.as_u32() > b.as_u32()) pc = ins.target;
                    break;
                }
                case 0x36: case 0x43: {
                    const auto b = pop(), a = pop();
                    if (a.as_u32() <= b.as_u32()) pc = ins.target;
                    break;
                }
                case 0x37: case 0x44: {
                    const auto b = pop(), a = pop();
                    if (a.as_u32() < b.as_u32()) pc = ins.target;
                    break;
                }
                case 0x45: {
                    const uint32_t k = pop().as_u32();
                    if (k < ins.targets.size()) pc = ins.targets[k];
                    break;
                }
                case 0xfe01: { const auto b = pop(), a = pop(); stack.push_back(LSVal::i32(a.u64 == b.u64 ? 1 : 0)); break; }
                case 0xfe02: { const auto b = pop(), a = pop(); stack.push_back(LSVal::i32(a.as_i32() > b.as_i32() ? 1 : 0)); break; }
                case 0xfe03: { const auto b = pop(), a = pop(); stack.push_back(LSVal::i32(a.u64 > b.u64 ? 1 : 0)); break; }
                case 0xfe04: { const auto b = pop(), a = pop(); stack.push_back(LSVal::i32(a.as_i32() < b.as_i32() ? 1 : 0)); break; }
                case 0xfe05: { const auto b = pop(), a = pop(); stack.push_back(LSVal::i32(a.u64 < b.u64 ? 1 : 0)); break; }
                case 0x58: { // add
                    const auto b = pop(), a = pop();
                    if (a.kind == LSValKind::StrPtr) {
                        auto r = a; r.aux += b.as_u32(); stack.push_back(r);
                    } else if (a.kind == LSValKind::I64 || b.kind == LSValKind::I64) {
                        stack.push_back(LSVal::i64(a.u64 + b.u64));
                    } else {
                        stack.push_back(LSVal::i32(static_cast<int32_t>(a.as_u32() + b.as_u32())));
                    }
                    break;
                }
                case 0x59: { // sub
                    const auto b = pop(), a = pop();
                    if (a.kind == LSValKind::I64 || b.kind == LSValKind::I64)
                        stack.push_back(LSVal::i64(a.u64 - b.u64));
                    else
                        stack.push_back(LSVal::i32(static_cast<int32_t>(a.as_u32() - b.as_u32())));
                    break;
                }
                case 0x5a: { // mul
                    const auto b = pop(), a = pop();
                    if (a.kind == LSValKind::I64 || b.kind == LSValKind::I64)
                        stack.push_back(LSVal::i64(a.u64 * b.u64));
                    else
                        stack.push_back(LSVal::i32(static_cast<int32_t>(a.as_u32() * b.as_u32())));
                    break;
                }
                case 0x5b: { // div
                    const auto b = pop(), a = pop();
                    const int32_t bv = b.as_i32();
                    if (!bv) ls_throw_managed(ctx, mod.image, method, ins.il, "System.DivideByZeroException", {}, {});
                    stack.push_back(LSVal::i32(a.as_i32() / bv));
                    break;
                }
                case 0x5c: { // div.un
                    const auto b = pop(), a = pop();
                    if (!b.u64) ls_throw_managed(ctx, mod.image, method, ins.il, "System.DivideByZeroException", {}, {});
                    if (a.kind == LSValKind::I64 || b.kind == LSValKind::I64)
                        stack.push_back(LSVal::i64(a.u64 / b.u64));
                    else
                        stack.push_back(LSVal::i32(static_cast<int32_t>(a.as_u32() / b.as_u32())));
                    break;
                }
                case 0x5d: { // rem
                    const auto b = pop(), a = pop();
                    const int32_t bv = b.as_i32();
                    if (!bv) ls_throw_managed(ctx, mod.image, method, ins.il, "System.DivideByZeroException", {}, {});
                    stack.push_back(LSVal::i32(a.as_i32() % bv));
                    break;
                }
                case 0x5f: { const auto b = pop(), a = pop(); stack.push_back(LSVal::i32(static_cast<int32_t>(a.as_u32() & b.as_u32()))); break; }
                case 0x60: { const auto b = pop(), a = pop(); stack.push_back(LSVal::i32(static_cast<int32_t>(a.as_u32() | b.as_u32()))); break; }
                case 0x61: { const auto b = pop(), a = pop(); stack.push_back(LSVal::i32(static_cast<int32_t>(a.as_u32() ^ b.as_u32()))); break; }
                case 0x62: { const auto b = pop(), a = pop(); stack.push_back(LSVal::i32(static_cast<int32_t>(a.as_u32() << (b.as_u32() & 31u)))); break; }
                case 0x63: { const auto b = pop(), a = pop(); stack.push_back(LSVal::i32(a.as_i32() >> (b.as_u32() & 31u))); break; }
                case 0x64: {
                    const auto b = pop(), a = pop();
                    if (a.kind == LSValKind::I64) stack.push_back(LSVal::i64(a.u64 >> (b.as_u32() & 63u)));
                    else stack.push_back(LSVal::i32(static_cast<int32_t>(a.as_u32() >> (b.as_u32() & 31u))));
                    break;
                }
                case 0xd6: { // add.ovf
                    const auto b = pop(), a = pop();
                    const int64_t sum = int64_t{a.as_i32()} + int64_t{b.as_i32()};
                    if (sum < INT32_MIN || sum > INT32_MAX)
                        ls_throw_managed(ctx, mod.image, method, ins.il, "System.OverflowException", {}, {});
                    stack.push_back(LSVal::i32(static_cast<int32_t>(sum)));
                    break;
                }
                case 0xda: { // sub.ovf
                    const auto b = pop(), a = pop();
                    const int64_t diff = int64_t{a.as_i32()} - int64_t{b.as_i32()};
                    if (diff < INT32_MIN || diff > INT32_MAX)
                        ls_throw_managed(ctx, mod.image, method, ins.il, "System.OverflowException", {}, {});
                    stack.push_back(LSVal::i32(static_cast<int32_t>(diff)));
                    break;
                }
                case 0x69: { // conv.i4
                    const auto a = pop();
                    if (a.kind == LSValKind::F64) stack.push_back(LSVal::i32(static_cast<int32_t>(a.as_f64())));
                    else stack.push_back(LSVal::i32(static_cast<int32_t>(a.u64)));
                    break;
                }
                case 0x6a: { // conv.i8
                    const auto a = pop();
                    stack.push_back(LSVal::i64(static_cast<uint64_t>(static_cast<int64_t>(a.as_i32()))));
                    break;
                }
                case 0x6c: { // conv.r8
                    const auto a = pop();
                    stack.push_back(LSVal::f64(static_cast<double>(a.as_i32())));
                    break;
                }
                case 0x6d: { // conv.u4
                    const auto a = pop();
                    stack.push_back(LSVal::i32(static_cast<int32_t>(static_cast<uint32_t>(a.u64))));
                    break;
                }
                case 0x6e: { // conv.u8
                    const auto a = pop();
                    stack.push_back(LSVal::i64(static_cast<uint64_t>(a.as_u32())));
                    break;
                }
                case 0xd3: case 0xe0: { // conv.i / conv.u
                    const auto a = pop();
                    if (a.kind == LSValKind::StrPtr) stack.push_back(a);
                    else stack.push_back(LSVal::i32(a.as_i32()));
                    break;
                }
                case 0x46: case 0x47: case 0x49: case 0x4a: case 0x4b: case 0x50: { // ldind.*
                    const auto r = pop();
                    if (r.kind == LSValKind::StrPtr) {
                        const auto& text = strings_.text(r.as_u32());
                        const size_t byte_off = r.aux;
                        const size_t total_bytes = text.size() * 2;
                        auto read_b = [&](size_t bo) -> uint8_t {
                            if (bo >= total_bytes) return 0;
                            const char16_t ch = text[bo / 2];
                            return (bo & 1u) ? static_cast<uint8_t>(ch >> 8) : static_cast<uint8_t>(ch & 0xffu);
                        };
                        if (op == 0x49) {
                            const uint32_t v = uint32_t(read_b(byte_off)) | (uint32_t(read_b(byte_off + 1)) << 8);
                            stack.push_back(LSVal::i32(static_cast<int32_t>(v)));
                        } else {
                            const uint32_t v = uint32_t(read_b(byte_off)) |
                                               (uint32_t(read_b(byte_off + 1)) << 8) |
                                               (uint32_t(read_b(byte_off + 2)) << 16) |
                                               (uint32_t(read_b(byte_off + 3)) << 24);
                            stack.push_back(LSVal::i32(static_cast<int32_t>(v)));
                        }
                    } else if (r.kind == LSValKind::SpanViewVal && r.aux2) {
                        // RVA int32 read (HashHelpers.Primes)
                        const size_t off = static_cast<size_t>(r.aux) * 4u;
                        int32_t v = 0;
                        if (off + 4 <= g.primes_rva.size()) std::memcpy(&v, g.primes_rva.data() + off, 4);
                        stack.push_back(LSVal::i32(v));
                    } else {
                        stack.push_back(ls_read_ref(r, ctx.site));
                    }
                    break;
                }
                case 0x51: case 0x52: case 0x54: { // stind.ref / stind.i1 / stind.i4
                    const auto v = pop();
                    const auto r = pop();
                    ls_write_ref(r, v, ctx.site);
                    break;
                }
                case 0x71: { // ldobj
                    const auto r = pop();
                    if (r.kind == LSValKind::RefEntry) {
                        // Handled together with stobj when copying Entry structs in TrimExcess
                        stack.push_back(r);
                    } else {
                        stack.push_back(ls_read_ref(r, ctx.site));
                    }
                    break;
                }
                case 0x81: { // stobj
                    const auto v = pop();
                    const auto r = pop();
                    if (r.kind == LSValKind::RefEntry && v.kind == LSValKind::RefEntry) {
                        const auto entry_copy = ls_obj(v.as_u32(), ctx.site).entries.at(v.aux);
                        ls_obj(r.as_u32(), ctx.site).entries.at(r.aux) = entry_copy;
                    } else {
                        ls_write_ref(r, v, ctx.site);
                    }
                    break;
                }
                case 0xfe15: { // initobj
                    const auto r = pop();
                    const auto& tname = types.at(ins.operand);
                    if (tname == "ScratchBuffer") {
                        const uint32_t id = ls_alloc(LSObjKind::ScratchBuf, t_elem);
                        ls_objects_[id - 1].elems.assign(8, LSVal::default_for(t_elem));
                        ls_write_ref(r, LSVal::obj(id), ctx.site);
                    } else if (tname == "Arrays") {
                        const uint32_t id = ls_alloc(LSObjKind::ObjArray, t_elem);
                        ls_objects_[id - 1].elems.assign(27, LSVal::obj(0));
                        ls_write_ref(r, LSVal::obj(id), ctx.site);
                    } else if (tname == "<>y__InlineArray2`1") {
                        const uint32_t id = ls_alloc(LSObjKind::ObjArray, t_elem);
                        ls_objects_[id - 1].elems.assign(2, LSVal::obj(0));
                        ls_write_ref(r, LSVal::obj(id), ctx.site);
                    } else {
                        ls_write_ref(r, LSVal::default_for(t_elem), ctx.site);
                    }
                    break;
                }
                case 0x72: { // ldstr
                    const auto& text = ustrings.at(ins.operand);
                    stack.push_back(LSVal::str(strings_.create(text)));
                    break;
                }
                case 0xd0: { // ldtoken
                    LSVal h;
                    if ((ins.operand >> 24) == 4u) {
                        h.kind = LSValKind::FieldHandle;
                        h.u64 = ins.operand;
                    } else {
                        h.kind = LSValKind::TypeHandle;
                        const auto& tn = types.at(ins.operand);
                        if (tn == "String") h.u64 = 2u;
                        else if (tn == "T" || tn == "M") {
                            h.u64 = (t_elem == linq_setops::Elem::Int) ? 1u :
                                    (t_elem == linq_setops::Elem::String) ? 2u : 3u;
                        } else {
                            h.u64 = 99u;
                        }
                    }
                    stack.push_back(h);
                    break;
                }
                case 0x8c: { // box
                    const auto v = pop();
                    if (t_elem == linq_setops::Elem::Int) stack.push_back(LSVal::i32(1)); // non-null boxed int
                    else stack.push_back(v); // string/ref preserves null/non-null directly!
                    break;
                }
                case 0x74: case 0x75: { // castclass / isinst
                    const auto v = pop();
                    const auto& tname = types.at(ins.operand);
                    const uint32_t id = v.as_u32();
                    bool match = false;
                    if (id) {
                        const auto& o = ls_obj(id, ctx.site);
                        if (tname == "AppendPrependIterator`1")
                            match = (o.kind == LSObjKind::AppendPrepend1 || o.kind == LSObjKind::AppendPrependN);
                        else if (tname == "ConcatIterator`1")
                            match = (o.kind == LSObjKind::Concat2 || o.kind == LSObjKind::ConcatN);
                        else if (tname == "Concat2Iterator`1") match = (o.kind == LSObjKind::Concat2);
                        else if (tname == "ConcatNIterator`1") match = (o.kind == LSObjKind::ConcatN);
                        else if (tname == "UnionIterator`1")
                            match = (o.kind == LSObjKind::Union2 || o.kind == LSObjKind::UnionN);
                        else if (tname == "Iterator`1") match = ls_is_iterator(o.kind);
                        else if (tname == "ICollection`1" || tname == "ICollection") match = ls_is_host_collection(o);
                        else if (tname == "IList`1") match = ls_is_host_list(o);
                        else if (tname == "HashSet`1") match = (o.kind == LSObjKind::HashSet);
                        else if (tname == "IEqualityComparer`1") match = (o.kind == LSObjKind::EqualityComparer);
                        else if (tname == "NonRandomizedStringEqualityComparer")
                            match = (o.kind == LSObjKind::EqualityComparer &&
                                     (o.cmp_mode == 1 || o.cmp_mode == 3 || o.cmp_mode == 5));
                        else if (tname == "T[]")
                            match = (o.kind == LSObjKind::ElemArray ||
                                     (o.kind == LSObjKind::HostEnumerable &&
                                      (o.host_value.kind == Kind::Array || o.host_value.kind == Kind::StringArray)));
                        else if (tname == "Int32[]") match = (o.kind == LSObjKind::IntArray);
                        else if (tname == "Entry[]") match = (o.kind == LSObjKind::EntryArray);
                    }
                    if (op == 0x75) {
                        stack.push_back(match ? v : LSVal::obj(0));
                    } else {
                        if (id && !match) ls_throw_managed(ctx, mod.image, method, ins.il, "System.InvalidCastException", {}, {});
                        stack.push_back(v);
                    }
                    break;
                }
                case 0x7b: { // ldfld
                    const auto target = pop();
                    const auto& f = fields.at(ins.operand);
                    if (target.kind == LSValKind::RefEntry) {
                        const auto& en = ls_obj(target.as_u32(), ctx.site).entries.at(target.aux);
                        if (f.name == "HashCode") stack.push_back(LSVal::i32(en.hash_code));
                        else if (f.name == "Next") stack.push_back(LSVal::i32(en.next));
                        else stack.push_back(en.value);
                    } else if (target.kind == LSValKind::RefSlot) {
                        const auto box = ls_read_ref(target, ctx.site);
                        const auto& o = ls_obj(box.as_u32(), ctx.site);
                        const auto it = o.fields.find(f.name);
                        stack.push_back(it == o.fields.end() ? LSVal::i32(0) : it->second);
                    } else {
                        const uint32_t id = target.as_u32();
                        if (!id) ls_throw_managed(ctx, mod.image, method, ins.il, "System.NullReferenceException", {}, {});
                        const auto& o = ls_obj(id, ctx.site);
                        const auto it = o.fields.find(f.name);
                        stack.push_back(it == o.fields.end() ? LSVal::i32(0) : it->second);
                    }
                    break;
                }
                case 0x7c: { // ldflda
                    const auto target = pop();
                    const auto& f = fields.at(ins.operand);
                    if (f.owner == "String" && f.name == "_firstChar") {
                        LSVal sp; sp.kind = LSValKind::StrPtr; sp.u64 = target.as_u32(); sp.aux = 0;
                        stack.push_back(sp);
                    } else if (target.kind == LSValKind::RefEntry) {
                        LSVal r = target;
                        r.kind = LSValKind::RefEntryField;
                        r.aux2 = (f.name == "HashCode") ? 0u : (f.name == "Next") ? 1u : 2u;
                        stack.push_back(r);
                    } else {
                        uint32_t id = target.as_u32();
                        if (target.kind == LSValKind::RefSlot) {
                            id = ls_read_ref(target, ctx.site).as_u32();
                        }
                        if (!id) ls_throw_managed(ctx, mod.image, method, ins.il, "System.NullReferenceException", {}, {});
                        LSVal r; r.kind = LSValKind::RefField; r.u64 = id; r.fname = f.name;
                        stack.push_back(std::move(r));
                    }
                    break;
                }
                case 0x7d: { // stfld
                    const auto val = pop();
                    const auto target = pop();
                    const auto& f = fields.at(ins.operand);
                    if (target.kind == LSValKind::RefEntry) {
                        auto& en = ls_obj(target.as_u32(), ctx.site).entries.at(target.aux);
                        if (f.name == "HashCode") en.hash_code = val.as_i32();
                        else if (f.name == "Next") en.next = val.as_i32();
                        else en.value = val;
                    } else {
                        uint32_t id = target.as_u32();
                        if (target.kind == LSValKind::RefSlot)
                            id = ls_read_ref(target, ctx.site).as_u32();
                        if (!id) ls_throw_managed(ctx, mod.image, method, ins.il, "System.NullReferenceException", {}, {});
                        ls_obj(id, ctx.site).fields[f.name] = val;
                    }
                    break;
                }
                case 0x7e: { // ldsfld
                    const auto& f = fields.at(ins.operand);
                    if (f.name == "<IsSizeOptimized>k__BackingField") {
                        const auto sw = lookup_switch(u"System.Linq.Enumerable.IsSizeOptimized");
                        stack.push_back(LSVal::i32(sw.value_or(false) ? 1 : 0));
                    } else if (f.owner == "String" && f.name == "Empty") {
                        stack.push_back(LSVal::str(strings_.symbol(u"")));
                    } else if (f.name == "WrappedAroundDefaultComparer") {
                        stack.push_back(LSVal::obj(ls_ensure_cmp(ls_cmp_wrapped_def_, 1, linq_setops::Elem::String)));
                    } else if (f.name == "WrappedAroundStringComparerOrdinal") {
                        stack.push_back(LSVal::obj(ls_ensure_cmp(ls_cmp_wrapped_ord_, 3, linq_setops::Elem::String, 5u)));
                    } else if (f.name == "WrappedAroundStringComparerOrdinalIgnoreCase") {
                        stack.push_back(LSVal::obj(ls_ensure_cmp(ls_cmp_wrapped_ord_ic_, 5, linq_setops::Elem::String, 6u)));
                    } else if (f.name == "IsLittleEndian") {
                        stack.push_back(LSVal::i32(1));
                    } else {
                        ctx.site.error(5, "unsupported static field in linked LINQ IL");
                    }
                    break;
                }
                case 0x8d: { // newarr
                    const int32_t len = pop().as_i32();
                    if (len < 0) ls_throw_managed(ctx, mod.image, method, ins.il, "System.OverflowException", {}, {});
                    const auto& tname = types.at(ins.operand);
                    if (tname == "Int32") {
                        const uint32_t id = ls_alloc(LSObjKind::IntArray);
                        ls_objects_[id - 1].ints.assign(static_cast<size_t>(len), 0);
                        stack.push_back(LSVal::obj(id));
                    } else if (tname == "Entry") {
                        const uint32_t id = ls_alloc(LSObjKind::EntryArray, t_elem);
                        ls_objects_[id - 1].entries.resize(static_cast<size_t>(len));
                        stack.push_back(LSVal::obj(id));
                    } else {
                        const uint32_t id = ls_alloc(LSObjKind::ElemArray, t_elem);
                        ls_objects_[id - 1].elems.assign(static_cast<size_t>(len), LSVal::default_for(t_elem));
                        stack.push_back(LSVal::obj(id));
                    }
                    break;
                }
                case 0x8e: { // ldlen
                    const uint32_t id = pop().as_u32();
                    if (!id) ls_throw_managed(ctx, mod.image, method, ins.il, "System.NullReferenceException", {}, {});
                    const auto& o = ls_obj(id, ctx.site);
                    if (o.kind == LSObjKind::IntArray) stack.push_back(LSVal::i32(static_cast<int32_t>(o.ints.size())));
                    else if (o.kind == LSObjKind::EntryArray) stack.push_back(LSVal::i32(static_cast<int32_t>(o.entries.size())));
                    else if (o.kind == LSObjKind::ElemArray || o.kind == LSObjKind::ObjArray)
                        stack.push_back(LSVal::i32(static_cast<int32_t>(o.elems.size())));
                    else if (o.kind == LSObjKind::HostEnumerable)
                        stack.push_back(LSVal::i32(ls_host_collection_count(o, ctx.site)));
                    else ctx.site.error(3, "ldlen on non-array");
                    break;
                }
                case 0x8f: { // ldelema
                    const int32_t idx = pop().as_i32();
                    const uint32_t id = pop().as_u32();
                    if (!id) ls_throw_managed(ctx, mod.image, method, ins.il, "System.NullReferenceException", {}, {});
                    const auto& o = ls_obj(id, ctx.site);
                    LSVal r; r.u64 = id; r.aux = static_cast<uint32_t>(idx);
                    if (o.kind == LSObjKind::IntArray) {
                        if (idx < 0 || static_cast<size_t>(idx) >= o.ints.size())
                            ls_throw_managed(ctx, mod.image, method, ins.il, "System.IndexOutOfRangeException", {}, {});
                        r.kind = LSValKind::RefIntElem;
                    } else if (o.kind == LSObjKind::EntryArray) {
                        if (idx < 0 || static_cast<size_t>(idx) >= o.entries.size())
                            ls_throw_managed(ctx, mod.image, method, ins.il, "System.IndexOutOfRangeException", {}, {});
                        r.kind = LSValKind::RefEntry;
                    } else {
                        if (idx < 0 || static_cast<size_t>(idx) >= o.elems.size())
                            ls_throw_managed(ctx, mod.image, method, ins.il, "System.IndexOutOfRangeException", {}, {});
                        r.kind = LSValKind::RefElemArray;
                    }
                    stack.push_back(r);
                    break;
                }
                case 0xa3: case 0x94: case 0x9a: { // ldelem
                    const int32_t idx = pop().as_i32();
                    const uint32_t id = pop().as_u32();
                    if (!id) ls_throw_managed(ctx, mod.image, method, ins.il, "System.NullReferenceException", {}, {});
                    const auto& o = ls_obj(id, ctx.site);
                    if (o.kind == LSObjKind::EntryArray) {
                        LSVal r; r.kind = LSValKind::RefEntry; r.u64 = id; r.aux = static_cast<uint32_t>(idx);
                        stack.push_back(r);
                    } else if (o.kind == LSObjKind::IntArray) {
                        stack.push_back(LSVal::i32(o.ints.at(static_cast<size_t>(idx))));
                    } else {
                        stack.push_back(o.elems.at(static_cast<size_t>(idx)));
                    }
                    break;
                }
                case 0xa4: case 0x9e: case 0xa2: { // stelem
                    const auto val = pop();
                    const int32_t idx = pop().as_i32();
                    const uint32_t id = pop().as_u32();
                    if (!id) ls_throw_managed(ctx, mod.image, method, ins.il, "System.NullReferenceException", {}, {});
                    auto& o = ls_obj(id, ctx.site);
                    if (o.kind == LSObjKind::IntArray) o.ints.at(static_cast<size_t>(idx)) = val.as_i32();
                    else o.elems.at(static_cast<size_t>(idx)) = val;
                    break;
                }
                case 0x7a: { // throw
                    const uint32_t ex_id = pop().as_u32();
                    if (!ex_id) ls_throw_managed(ctx, mod.image, method, ins.il, "System.NullReferenceException", {}, {});
                    const auto& ex = ls_obj(ex_id, ctx.site);
                    ls_throw_managed(ctx, mod.image, method, ins.il, ex.exc_type, ex.exc_param, ex.exc_msg);
                }
                case 0xdd: case 0xde: { // leave / leave.s
                    stack.clear();
                    std::vector<uint32_t> leaving;
                    for (uint32_t hi = 0; hi < fn.handlers.size(); ++hi) {
                        const auto& h = fn.handlers[hi];
                        if (h.fault || h.catch_type) continue;
                        if (cur_pc >= h.begin && cur_pc < h.end &&
                            !(ins.target >= h.begin && ins.target < h.end)) {
                            leaving.push_back(hi);
                        }
                    }
                    if (leaving.empty()) {
                        pc = ins.target;
                    } else {
                        eh_leaving = true;
                        eh_target = ins.target;
                        eh_queue = std::move(leaving);
                        eh_pos = 0;
                        pc = fn.handlers[eh_queue[0]].handler;
                    }
                    break;
                }
                case 0xdc: { // endfinally
                    stack.clear();
                    ++eh_pos;
                    if (eh_pos < eh_queue.size()) {
                        pc = fn.handlers[eh_queue[eh_pos]].handler;
                    } else if (eh_unwinding) {
                        auto ex = pending_exc;
                        pending_exc = nullptr;
                        eh_unwinding = false;
                        eh_queue.clear();
                        std::rethrow_exception(ex);
                    } else if (eh_leaving) {
                        eh_leaving = false;
                        eh_queue.clear();
                        pc = eh_target;
                    }
                    break;
                }
                case 0x73: { // newobj
                    const auto& r = refs.at(ins.operand);
                    std::vector<LSVal> cargs(r.param_count + 1);
                    for (uint32_t i = r.param_count; i > 0; --i) cargs[i] = pop();

                    // Exception & ValueTuple constructors (CoreLib services)
                    if (r.owner == "ArgumentNullException") {
                        emit_svc(ins, "ArgumentNullException::.ctor");
                        const uint32_t eid = ls_alloc(LSObjKind::ExceptionObj);
                        auto& eo = ls_objects_[eid - 1];
                        eo.exc_type = "System.ArgumentNullException";
                        if (r.param_count == 1 && cargs[1].as_u32()) eo.exc_param = strings_.text(cargs[1].as_u32());
                        stack.push_back(LSVal::obj(eid));
                        break;
                    }
                    if (r.owner == "ArgumentOutOfRangeException") {
                        emit_svc(ins, "ArgumentOutOfRangeException::.ctor");
                        const uint32_t eid = ls_alloc(LSObjKind::ExceptionObj);
                        auto& eo = ls_objects_[eid - 1];
                        eo.exc_type = "System.ArgumentOutOfRangeException";
                        if (r.param_count == 1 && cargs[1].as_u32()) eo.exc_param = strings_.text(cargs[1].as_u32());
                        stack.push_back(LSVal::obj(eid));
                        break;
                    }
                    if (r.owner == "InvalidOperationException") {
                        emit_svc(ins, "InvalidOperationException::.ctor");
                        const uint32_t eid = ls_alloc(LSObjKind::ExceptionObj);
                        auto& eo = ls_objects_[eid - 1];
                        eo.exc_type = "System.InvalidOperationException";
                        if (r.param_count == 1 && cargs[1].as_u32()) eo.exc_msg = strings_.text(cargs[1].as_u32());
                        stack.push_back(LSVal::obj(eid));
                        break;
                    }
                    if (r.owner == "NotSupportedException" || r.owner == "OverflowException" ||
                        r.owner == "ArgumentException" || r.owner == "OutOfMemoryException") {
                        emit_svc(ins, r.owner == "OutOfMemoryException" ? "InvalidOperationException::.ctor" : (r.owner + "::.ctor"));
                        const uint32_t eid = ls_alloc(LSObjKind::ExceptionObj);
                        auto& eo = ls_objects_[eid - 1];
                        eo.exc_type = "System." + r.owner;
                        if (r.param_count == 1 && cargs[1].as_u32()) eo.exc_msg = strings_.text(cargs[1].as_u32());
                        stack.push_back(LSVal::obj(eid));
                        break;
                    }
                    if (r.owner == "ValueTuple`2") {
                        emit_svc(ins, "ValueTuple`2::.ctor");
                        stack.push_back(LSVal::pair(t_elem_res, cargs[1].as_u32(), cargs[2].as_u32()));
                        break;
                    }

                    // Managed classes whose .ctor runs real System.Linq.dll / CoreLib IL
                    LSObjKind ok = LSObjKind::ObjArray;
                    if (r.owner == "AppendPrepend1Iterator`1") ok = LSObjKind::AppendPrepend1;
                    else if (r.owner == "AppendPrependN`1") ok = LSObjKind::AppendPrependN;
                    else if (r.owner == "Concat2Iterator`1") ok = LSObjKind::Concat2;
                    else if (r.owner == "ConcatNIterator`1") ok = LSObjKind::ConcatN;
                    else if (r.owner == "DistinctIterator`1") ok = LSObjKind::Distinct;
                    else if (r.owner == "UnionIterator2`1") ok = LSObjKind::Union2;
                    else if (r.owner == "UnionIteratorN`1") ok = LSObjKind::UnionN;
                    else if (r.owner == "<ExceptIterator>d__88`1") ok = LSObjKind::ExceptSm;
                    else if (r.owner == "<IntersectIterator>d__121`1") ok = LSObjKind::IntersectSm;
                    else if (r.owner == "<ZipIterator>d__361`2") ok = LSObjKind::Zip2Sm;
                    else if (r.owner == "<ZipIterator>d__362`3") ok = LSObjKind::Zip3Sm;
                    else if (r.owner == "SingleLinkedNode`1") ok = LSObjKind::SingleLinkedNode;
                    else if (r.owner == "HashSet`1") ok = LSObjKind::HashSet;
                    else ctx.site.error(5, "unsupported newobj in linked LINQ IL");

                    const uint32_t obj_id = ls_alloc(ok, t_elem, t_elem2, t_elem_res);
                    cargs[0] = LSVal::obj(obj_id);
                    call_decoded(ins, r.in_core, r.def_token, t_elem, t_elem2, t_elem_res, std::move(cargs));
                    stack.push_back(LSVal::obj(obj_id));
                    break;
                }
                case 0x28: case 0x6f: { // call / callvirt
                    const auto& r = refs.at(ins.operand);
                    const uint32_t total = r.param_count + (r.has_this ? 1u : 0u);
                    std::vector<LSVal> cargs(total);
                    for (uint32_t i = total; i > 0; --i) cargs[i - 1] = pop();

                    // Special handling: SegmentedArrayBuilder`1::.ctor initializes struct local via RefSlot
                    if (r.owner == "SegmentedArrayBuilder`1" && r.name == ".ctor" && r.def_token) {
                        const uint32_t sid = ls_alloc(LSObjKind::SegBuilder, t_elem);
                        ls_write_ref(cargs[0], LSVal::obj(sid), ctx.site);
                        cargs[0] = LSVal::obj(sid);
                        call_decoded(ins, false, r.def_token, t_elem, t_elem2, t_elem_res, std::move(cargs));
                        break;
                    }
                    // For other SegmentedArrayBuilder`1 instance calls, unwrap RefSlot -> Obj
                    if (r.owner == "SegmentedArrayBuilder`1" && r.def_token) {
                        if (cargs[0].kind == LSValKind::RefSlot)
                            cargs[0] = ls_read_ref(cargs[0], ctx.site);
                        LSVal ret = call_decoded(ins, false, r.def_token, t_elem, t_elem2, t_elem_res, std::move(cargs));
                        if (ret.kind != LSValKind::Empty) stack.push_back(std::move(ret));
                        break;
                    }
                    // System.Linq.SR resource getters (real resource loaded from System.Linq.dll)
                    if (!in_core && r.owner == "SR") {
                        if (r.name == "get_NoElements") {
                            ls_emit_edge(ctx, mod.image, method, ins.il, ins.operand,
                                         mod.image, mod.image.methods.at((g.m_sr_no_elem & 0xffffffu) - 1), "service");
                            stack.push_back(LSVal::str(strings_.create(g.msg_no_elements)));
                            break;
                        }
                        if (r.name == "get_MoreThanOneElement") {
                            ls_emit_edge(ctx, mod.image, method, ins.il, ins.operand,
                                         mod.image, mod.image.methods.at((g.m_sr_more_one & 0xffffffu) - 1), "service");
                            stack.push_back(LSVal::str(strings_.create(g.msg_more_than_one)));
                            break;
                        }
                    }

                    // Virtual dispatch on System.Linq.dll iterators / state machines / SingleLinkedNode
                    if (op == 0x6f && r.has_this) {
                        const uint32_t recv_id = cargs[0].as_u32();
                        // Special case: constrained. T callvirt Object::GetHashCode (HashSet<int>)
                        if (ins.constraint && r.name == "GetHashCode") {
                            emit_svc(ins, "Object::GetHashCode");
                            const LSVal v = ls_read_ref(cargs[0], ctx.site);
                            stack.push_back(LSVal::i32(v.as_i32()));
                            break;
                        }
                        // Func`3::Invoke (user selector in Zip)
                        if (r.owner == "Func`3" && r.name == "Invoke") {
                            emit_svc(ins, "Func`3::Invoke");
                            const Value fn_val = cargs[0].host;
                            if (!fn_val.bits) ls_throw_managed(ctx, mod.image, method, ins.il, "System.NullReferenceException", {}, {});
                            const Value a1 = ls_to_host_elem(cargs[1], t_elem, ctx.site);
                            const Value a2 = ls_to_host_elem(cargs[2], t_elem2, ctx.site);
                            SequenceServiceSite svc{&mod.image, &method, &ins};
                            const Value res = invoke_delegate(fn_val, {a1, a2}, ctx.site, ctx.suppress_audit ? nullptr : &svc);
                            stack.push_back(ls_from_host_elem(res, t_elem_res, ctx.site));
                            break;
                        }
                        // CoreLib String::get_Length
                        if (r.owner == "String" && r.name == "get_Length") {
                            emit_svc(ins, "String::get_Length");
                            const uint32_t sid = cargs[0].as_u32();
                            if (!sid) ls_throw_managed(ctx, mod.image, method, ins.il, "System.NullReferenceException", {}, {});
                            stack.push_back(LSVal::i32(static_cast<int32_t>(strings_.text(sid).size())));
                            break;
                        }
                        // ArrayPool`1::Rent / Return
                        if (r.owner == "ArrayPool`1") {
                            if (r.name == "Rent") {
                                emit_svc(ins, "ArrayPool`1::Rent");
                                const int32_t min_len = cargs[1].as_i32();
                                const uint32_t aid = ls_alloc(LSObjKind::ElemArray, t_elem);
                                ls_objects_[aid - 1].elems.assign(static_cast<size_t>(std::max(min_len, 16)), LSVal::default_for(t_elem));
                                stack.push_back(LSVal::obj(aid));
                                break;
                            }
                            if (r.name == "Return") {
                                emit_svc(ins, "ArrayPool`1::Return");
                                break;
                            }
                        }
                        // Array::Clone
                        if (r.owner == "Array" && r.name == "Clone") {
                            emit_svc(ins, "Array::Clone");
                            if (!recv_id) ls_throw_managed(ctx, mod.image, method, ins.il, "System.NullReferenceException", {}, {});
                            const auto& orig = ls_obj(recv_id, ctx.site);
                            const auto kind = orig.kind;
                            const auto elem = orig.elem;
                            auto ints = orig.ints;
                            auto entries = orig.entries;
                            auto elems = orig.elems;
                            const uint32_t nid = ls_alloc(kind, elem);
                            ls_objects_[nid - 1].ints = std::move(ints);
                            ls_objects_[nid - 1].entries = std::move(entries);
                            ls_objects_[nid - 1].elems = std::move(elems);
                            stack.push_back(LSVal::obj(nid));
                            break;
                        }
                        // EqualityComparer / IEqualityComparer / Object::Equals
                        if (r.owner == "EqualityComparer`1" || r.owner == "IEqualityComparer`1" ||
                            (r.owner == "Object" && r.name == "Equals") ||
                            r.owner == "NonRandomizedStringEqualityComparer") {
                            if (!recv_id) ls_throw_managed(ctx, mod.image, method, ins.il, "System.NullReferenceException", {}, {});
                            const auto& co = ls_obj(recv_id, ctx.site);
                            if (r.name == "GetRandomizedEqualityComparer") {
                                const uint32_t nid = ls_alloc(LSObjKind::EqualityComparer, linq_setops::Elem::String);
                                ls_objects_[nid - 1].cmp_mode = (co.cmp_mode == 5) ? 7u : 6u;
                                ls_objects_[nid - 1].host_cmp_bits = co.host_cmp_bits;
                                stack.push_back(LSVal::obj(nid));
                                break;
                            }
                            if (r.owner == "Object" && r.name == "Equals") {
                                emit_svc(ins, "Object::Equals");
                                const uint32_t o2 = cargs[1].as_u32();
                                bool eq = (recv_id == o2);
                                if (!eq && o2 && co.kind == LSObjKind::EqualityComparer &&
                                    ls_obj(o2, ctx.site).kind == LSObjKind::EqualityComparer) {
                                    const auto& c2 = ls_obj(o2, ctx.site);
                                    const auto norm = [](uint32_t m) -> uint32_t {
                                        if (m == 0 || m == 1) return 0; // Default
                                        if (m == 2 || m == 3 || m == 6) return 2; // Ordinal
                                        if (m == 4 || m == 5 || m == 7) return 4; // OrdinalIgnoreCase
                                        return m;
                                    };
                                    eq = norm(co.cmp_mode) == norm(c2.cmp_mode) &&
                                         co.host_cmp_bits == c2.host_cmp_bits;
                                }
                                stack.push_back(LSVal::i32(eq ? 1 : 0));
                                break;
                            }
                            if (r.name == "GetHashCode") {
                                if (co.cmp_mode == 1 || co.cmp_mode == 3) {
                                    // NonRandomizedStringEqualityComparer::GetHashCode (real CoreLib IL!)
                                    LSVal h = call_decoded(ins, true, g.c_nonrand_hash, linq_setops::Elem::String,
                                                           t_elem2, t_elem_res, std::move(cargs));
                                    stack.push_back(h);
                                } else {
                                    emit_svc(ins, "IEqualityComparer`1::GetHashCode");
                                    const uint32_t sid = cargs[1].as_u32();
                                    if (t_elem == linq_setops::Elem::Int) {
                                        stack.push_back(LSVal::i32(cargs[1].as_i32()));
                                    } else if (!sid) {
                                        stack.push_back(LSVal::i32(0));
                                    } else {
                                        const bool ic = (co.cmp_mode == 4 || co.cmp_mode == 5 || co.cmp_mode == 7);
                                        stack.push_back(LSVal::i32(static_cast<int32_t>(ordinal_string_hash(strings_.text(sid), ic))));
                                    }
                                }
                                break;
                            }
                            if (r.name == "Equals") {
                                if (co.cmp_mode == 1 || co.cmp_mode == 3) {
                                    // NonRandomizedStringEqualityComparer::Equals (real CoreLib IL!)
                                    LSVal eq = call_decoded(ins, true, g.c_nonrand_equals, linq_setops::Elem::String,
                                                            t_elem2, t_elem_res, std::move(cargs));
                                    stack.push_back(eq);
                                } else {
                                    emit_svc(ins, r.owner == "EqualityComparer`1" ? "EqualityComparer`1::Equals" : "IEqualityComparer`1::Equals");
                                    bool eq = false;
                                    if (t_elem == linq_setops::Elem::Int) {
                                        eq = cargs[1].as_i32() == cargs[2].as_i32();
                                    } else {
                                        const uint32_t s1 = cargs[1].as_u32(), s2 = cargs[2].as_u32();
                                        if (s1 == s2) eq = true;
                                        else if (!s1 || !s2) eq = false;
                                        else {
                                            const auto& a = strings_.text(s1);
                                            const auto& b = strings_.text(s2);
                                            if (co.cmp_mode == 4 || co.cmp_mode == 5 || co.cmp_mode == 7) {
                                                eq = a.size() == b.size();
                                                for (size_t i = 0; eq && i < a.size(); ++i) {
                                                    auto ca = a[i], cb = b[i];
                                                    if (ca >= u'a' && ca <= u'z') ca = static_cast<char16_t>(ca - 32);
                                                    if (cb >= u'a' && cb <= u'z') cb = static_cast<char16_t>(cb - 32);
                                                    eq = (ca == cb);
                                                }
                                            } else {
                                                eq = (a == b);
                                            }
                                        }
                                    }
                                    stack.push_back(LSVal::i32(eq ? 1 : 0));
                                }
                                break;
                            }
                        }

                        // Null receiver check for remaining virtual calls
                        if (!recv_id) ls_throw_managed(ctx, mod.image, method, ins.il, "System.NullReferenceException", {}, {});
                        const auto& recv = ls_obj(recv_id, ctx.site);

                        // HashSet<T> virtual/interface methods (ICollection<T>.get_Count, CopyTo, Add, Remove, UnionWith)
                        if (recv.kind == LSObjKind::HashSet) {
                            uint32_t htok = 0;
                            if (r.name == "get_Count") htok = g.c_hs_get_count;
                            else if (r.name == "CopyTo" && r.param_count == 2) htok = g.c_hs_copy2;
                            else if (r.name == "Add" && r.param_count == 1) htok = g.c_hs_add;
                            else if (r.name == "Remove" && r.param_count == 1) htok = g.c_hs_remove;
                            else if (r.name == "UnionWith" && r.param_count == 1) htok = g.c_hs_union_with;
                            else if (r.name == "get_EffectiveComparer") {
                                const auto it = recv.fields.find("_comparer");
                                LSVal cmp = (it != recv.fields.end() && it->second.as_u32())
                                    ? it->second
                                    : LSVal::obj(recv.elem == linq_setops::Elem::String
                                        ? ls_ensure_cmp(ls_cmp_default_str_, 0, linq_setops::Elem::String)
                                        : ls_ensure_cmp(ls_cmp_default_int_, 0, linq_setops::Elem::Int));
                                stack.push_back(cmp);
                                break;
                            }
                            if (htok) {
                                LSVal ret = call_decoded(ins, true, htok, recv.elem, recv.elem2, recv.elem_res, std::move(cargs));
                                if (ret.kind != LSValKind::Empty) stack.push_back(std::move(ret));
                                break;
                            }
                        }

                        // Host collections (ICollection<T>::get_Count, CopyTo, IList<T>::get_Item)
                        if ((r.owner == "ICollection`1" || r.owner == "ICollection") && r.name == "get_Count") {
                            emit_svc(ins, r.owner + "::get_Count");
                            stack.push_back(LSVal::i32(ls_host_collection_count(recv, ctx.site)));
                            break;
                        }
                        if (r.owner == "ICollection`1" && r.name == "CopyTo") {
                            emit_svc(ins, "ICollection`1::CopyTo");
                            const uint32_t dst_id = cargs[1].as_u32();
                            const int32_t dst_idx = cargs[2].as_i32();
                            const int32_t cnt = ls_host_collection_count(recv, ctx.site);
                            auto& dst = ls_obj(dst_id, ctx.site);
                            for (int32_t i = 0; i < cnt; ++i)
                                dst.elems.at(static_cast<size_t>(dst_idx + i)) = ls_host_list_item(recv, i, ctx.site);
                            break;
                        }
                        if (r.owner == "IList`1" && r.name == "get_Item") {
                            emit_svc(ins, "IList`1::get_Item");
                            stack.push_back(ls_host_list_item(recv, cargs[1].as_i32(), ctx.site));
                            break;
                        }

                        // Check System.Linq.dll virtual target first (Iterator, Concat, AppendPrepend, Distinct, Union, Except, Intersect, Zip, SingleLinkedNode)
                        const uint32_t vtok = ls_resolve_virtual(g, recv.kind, r.name, r.param_count);
                        if (vtok) {
                            LSVal ret = call_decoded(ins, false, vtok, recv.elem, recv.elem2, recv.elem_res, std::move(cargs));
                            if (ret.kind != LSValKind::Empty) stack.push_back(std::move(ret));
                            break;
                        }

                        // HostEnumerable / HostEnumerator interface dispatch (IEnumerable<T>, IEnumerator<T>, IEnumerator, IDisposable)
                        if (r.name == "GetEnumerator" && (recv.kind == LSObjKind::HostEnumerable || recv.kind == LSObjKind::ElemArray)) {
                            emit_svc(ins, "IEnumerable`1::GetEnumerator");
                            stack.push_back(ls_host_enumerator_open(ctx, mod.image, method, ins, recv_id));
                            break;
                        }
                        if (r.name == "MoveNext" && recv.kind == LSObjKind::HostEnumerator) {
                            emit_svc(ins, "IEnumerator::MoveNext");
                            stack.push_back(ls_host_enumerator_move(ctx, mod.image, method, ins, recv_id));
                            break;
                        }
                        if (r.name == "get_Current" && recv.kind == LSObjKind::HostEnumerator) {
                            emit_svc(ins, "IEnumerator`1::get_Current");
                            stack.push_back(ls_host_enumerator_current(ctx, mod.image, method, ins, recv_id));
                            break;
                        }
                        if (r.name == "Dispose" && recv.kind == LSObjKind::HostEnumerator) {
                            emit_svc(ins, "IDisposable::Dispose");
                            ls_host_enumerator_dispose(ctx, mod.image, method, ins, recv_id);
                            break;
                        }
                    }

                    // Non-virtual decoded calls (System.Linq.dll or CoreLib)
                    if (r.def_token) {
                        linq_setops::Elem ce1 = t_elem, ce2 = t_elem2, cer = t_elem_res;
                        if (r.has_this && !cargs.empty() && cargs[0].kind == LSValKind::Obj && cargs[0].as_u32()) {
                            const auto& ro = ls_obj(cargs[0].as_u32(), ctx.site);
                            ce1 = ro.elem; ce2 = ro.elem2; cer = ro.elem_res;
                        }
                        LSVal ret = call_decoded(ins, r.in_core, r.def_token, ce1, ce2, cer, std::move(cargs));
                        if (ret.kind != LSValKind::Empty) stack.push_back(std::move(ret));
                        break;
                    }

                    // CoreLib / System.Linq service calls
                    if (r.owner == "Object" && r.name == ".ctor") {
                        emit_svc(ins, "Object::.ctor");
                        break;
                    }
                    if (r.owner == "Environment" && r.name == "get_CurrentManagedThreadId") {
                        emit_svc(ins, "Environment::get_CurrentManagedThreadId");
                        stack.push_back(LSVal::i32(AppDomainState::managed_thread_id()));
                        break;
                    }
                    if (r.owner == "EqualityComparer`1" && r.name == "get_Default") {
                        emit_svc(ins, "EqualityComparer`1::get_Default");
                        // When called from NonRandomizedStringEqualityComparer::GetStringComparer, always string default!
                        const linq_setops::Elem de = (in_core && method_tok == g.c_nonrand_get_cmp)
                            ? linq_setops::Elem::String : t_elem;
                        const uint32_t cid = (de == linq_setops::Elem::String)
                            ? ls_ensure_cmp(ls_cmp_default_str_, 0, linq_setops::Elem::String)
                            : ls_ensure_cmp(ls_cmp_default_int_, 0, linq_setops::Elem::Int);
                        stack.push_back(LSVal::obj(cid));
                        break;
                    }
                    if (r.owner == "StringComparer" && (r.name == "get_Ordinal" || r.name == "get_OrdinalIgnoreCase")) {
                        emit_svc(ins, "StringComparer::" + r.name);
                        const bool ic = (r.name == "get_OrdinalIgnoreCase");
                        const uint32_t cid = ic
                            ? ls_ensure_cmp(ls_cmp_ordinal_ic_, 4, linq_setops::Elem::String, 6u)
                            : ls_ensure_cmp(ls_cmp_ordinal_, 2, linq_setops::Elem::String, 5u);
                        stack.push_back(LSVal::obj(cid));
                        break;
                    }
                    if (r.owner == "Type" && r.name == "GetTypeFromHandle") {
                        emit_svc(ins, "Type::GetTypeFromHandle");
                        stack.push_back(cargs[0]);
                        break;
                    }
                    if (r.owner == "Type" && r.name == "get_IsValueType") {
                        emit_svc(ins, "Type::get_IsValueType");
                        // 1 = Int32 (value type), 2 = String (ref type), 3 = ValueTuple (value type)
                        stack.push_back(LSVal::i32(cargs[0].u64 == 1u || cargs[0].u64 == 3u ? 1 : 0));
                        break;
                    }
                    if (r.owner == "Type" && r.name == "op_Equality") {
                        emit_svc(ins, "Type::op_Equality");
                        stack.push_back(LSVal::i32(cargs[0].u64 == cargs[1].u64 ? 1 : 0));
                        break;
                    }
                    if (r.owner == "RuntimeHelpers" && r.name == "IsReferenceOrContainsReferences") {
                        emit_svc(ins, "RuntimeHelpers::IsReferenceOrContainsReferences");
                        stack.push_back(LSVal::i32(t_elem != linq_setops::Elem::Int ? 1 : 0));
                        break;
                    }
                    if (r.owner == "RuntimeHelpers" && r.name == "CreateSpan") {
                        emit_svc(ins, "RuntimeHelpers::CreateSpan");
                        LSVal sv; sv.kind = LSValKind::SpanViewVal; sv.u64 = 0; sv.aux = 0;
                        sv.aux2 = static_cast<uint32_t>(g.primes_rva.size() / 4u); // non-zero marks RVA primes span!
                        stack.push_back(sv);
                        break;
                    }
                    if (r.owner == "Array" && r.name == "Empty") {
                        emit_svc(ins, "Array::Empty");
                        const uint32_t aid = ls_alloc(LSObjKind::ElemArray, t_elem);
                        stack.push_back(LSVal::obj(aid));
                        break;
                    }
                    if (r.owner == "Array" && r.name == "Clear") {
                        emit_svc(ins, r.param_count == 3 ? "Array::Clear3" : "Array::Clear");
                        auto& ao = ls_obj(cargs[0].as_u32(), ctx.site);
                        const size_t start = r.param_count == 3 ? static_cast<size_t>(cargs[1].as_i32()) : 0u;
                        const size_t cnt = r.param_count == 3 ? static_cast<size_t>(cargs[2].as_i32()) : ao.elems.size();
                        for (size_t i = start; i < start + cnt && i < ao.elems.size(); ++i)
                            ao.elems[i] = LSVal::default_for(ao.elem);
                        break;
                    }
                    if (r.owner == "Array" && r.name == "Copy") {
                        emit_svc(ins, "Array::Copy");
                        const bool offset = r.param_count == 5;
                        if ((!offset && r.param_count != 3) || cargs.size() != static_cast<size_t>(r.param_count))
                            ctx.site.error(5, "unsupported array copy signature");
                        const auto& src = ls_obj(cargs[0].as_u32(), ctx.site);
                        auto& dst = ls_obj(cargs[offset ? 2 : 1].as_u32(), ctx.site);
                        const size_t from = offset ? static_cast<size_t>(cargs[1].as_i32()) : 0u;
                        const size_t to = offset ? static_cast<size_t>(cargs[3].as_i32()) : 0u;
                        const size_t cnt = static_cast<size_t>(cargs.back().as_i32());
                        const auto copy = [&](const auto& input, auto& output) {
                            if (from > input.size() || cnt > input.size() - from ||
                                to > output.size() || cnt > output.size() - to)
                                ctx.site.error(3, "invalid linked array copy range");
                            if (src.kind != dst.kind)
                                ctx.site.error(5, "unsupported linked array copy types");
                            if (&src == &dst && from < to) {
                                for (size_t i = cnt; i > 0; --i) output[to + i - 1] = input[from + i - 1];
                            } else {
                                for (size_t i = 0; i < cnt; ++i) output[to + i] = input[from + i];
                            }
                        };
                        if (src.kind == LSObjKind::EntryArray) copy(src.entries, dst.entries);
                        else if (src.kind == LSObjKind::IntArray) copy(src.ints, dst.ints);
                        else copy(src.elems, dst.elems);
                        break;
                    }
                    if (r.owner == "Array" && r.name == "get_MaxLength") {
                        emit_svc(ins, "Array::get_MaxLength");
                        stack.push_back(LSVal::i32(0x7FFFFFC7));
                        break;
                    }
                    if (r.owner == "GC" && r.name == "AllocateUninitializedArray") {
                        emit_svc(ins, "GC::AllocateUninitializedArray");
                        const int32_t len = cargs[0].as_i32();
                        const uint32_t aid = ls_alloc(LSObjKind::ElemArray, t_elem);
                        ls_objects_[aid - 1].elems.assign(static_cast<size_t>(len), LSVal::default_for(t_elem));
                        stack.push_back(LSVal::obj(aid));
                        break;
                    }
                    if (r.owner == "ArrayPool`1" && r.name == "get_Shared") {
                        emit_svc(ins, "ArrayPool`1::get_Shared");
                        if (!ls_array_pool_) ls_array_pool_ = ls_alloc(LSObjKind::ArrayPool);
                        stack.push_back(LSVal::obj(ls_array_pool_));
                        break;
                    }
                    if (r.owner == "<PrivateImplementationDetails>") {
                        // InlineArrayAsSpan / InlineArrayAsReadOnlySpan / InlineArrayElementRef
                        const LSVal buf = ls_read_ref(cargs[0], ctx.site);
                        if (r.name == "InlineArrayElementRef") {
                            LSVal ref; ref.kind = LSValKind::RefElemArray; ref.u64 = buf.as_u32(); ref.aux = cargs[1].as_u32();
                            stack.push_back(ref);
                        } else {
                            LSVal sv; sv.kind = LSValKind::SpanViewVal; sv.u64 = buf.as_u32(); sv.aux = 0; sv.aux2 = 0;
                            // length is stored in cargs[1] or elems.size(); reuse host.bits for len when !is_rva
                            sv.host.bits = cargs[1].as_u32();
                            stack.push_back(sv);
                        }
                        break;
                    }
                    if (r.owner == "Span`1" || r.owner == "ReadOnlySpan`1" || r.owner == "MemoryExtensions") {
                        const auto get_span = [&](const LSVal& v) -> LSVal {
                            return (v.kind == LSValKind::RefSlot || v.kind == LSValKind::RefField)
                                ? ls_read_ref(v, ctx.site) : v;
                        };
                        if (r.owner == "MemoryExtensions" && r.name == "AsSpan") {
                            emit_svc(ins, "MemoryExtensions::AsSpan");
                            const uint32_t aid = cargs[0].as_u32();
                            const uint32_t start = cargs[1].as_u32();
                            const uint32_t total_len = static_cast<uint32_t>(ls_obj(aid, ctx.site).elems.size());
                            LSVal sv; sv.kind = LSValKind::SpanViewVal; sv.u64 = aid; sv.aux = start;
                            sv.host.bits = total_len - start;
                            stack.push_back(sv);
                            break;
                        }
                        if (r.name == "op_Implicit") {
                            emit_svc(ins, r.owner + "::op_Implicit");
                            if (cargs[0].kind == LSValKind::SpanViewVal) {
                                stack.push_back(cargs[0]);
                            } else {
                                const uint32_t aid = cargs[0].as_u32();
                                LSVal sv; sv.kind = LSValKind::SpanViewVal; sv.u64 = aid; sv.aux = 0;
                                sv.host.bits = aid ? static_cast<uint32_t>(ls_obj(aid, ctx.site).elems.size()) : 0u;
                                stack.push_back(sv);
                            }
                            break;
                        }
                        if (r.name == "get_Length") {
                            emit_svc(ins, r.owner + "::get_Length");
                            const LSVal sv = get_span(cargs[0]);
                            stack.push_back(LSVal::i32(static_cast<int32_t>(sv.aux2 ? sv.aux2 : sv.host.bits)));
                            break;
                        }
                        if (r.name == "get_IsEmpty") {
                            emit_svc(ins, "ReadOnlySpan`1::get_IsEmpty");
                            const LSVal sv = get_span(cargs[0]);
                            stack.push_back(LSVal::i32((sv.aux2 ? sv.aux2 : sv.host.bits) == 0 ? 1 : 0));
                            break;
                        }
                        if (r.name == "get_Item") {
                            emit_svc(ins, r.owner + "::get_Item");
                            const LSVal sv = get_span(cargs[0]);
                            const uint32_t idx = cargs[1].as_u32();
                            if (sv.aux2) {
                                LSVal pv; pv.kind = LSValKind::SpanViewVal; pv.aux = sv.aux + idx; pv.aux2 = sv.aux2;
                                stack.push_back(pv);
                            } else {
                                LSVal ref; ref.kind = LSValKind::RefSpanElem; ref.u64 = sv.as_u32(); ref.aux = sv.aux + idx;
                                stack.push_back(ref);
                            }
                            break;
                        }
                        if (r.name == "Slice") {
                            emit_svc(ins, r.owner + (r.param_count == 2 ? "::Slice2" : "::Slice1"));
                            LSVal sv = get_span(cargs[0]);
                            const uint32_t start = cargs[1].as_u32();
                            const uint32_t cur_len = sv.aux2 ? sv.aux2 : sv.host.bits;
                            const uint32_t new_len = r.param_count == 2 ? cargs[2].as_u32() : (cur_len - start);
                            sv.aux += start;
                            if (sv.aux2) sv.aux2 = new_len;
                            else sv.host.bits = new_len;
                            stack.push_back(sv);
                            break;
                        }
                        if (r.name == "CopyTo") {
                            emit_svc(ins, r.owner + "::CopyTo");
                            const LSVal src = get_span(cargs[0]);
                            const LSVal dst = get_span(cargs[1]);
                            const uint32_t cnt = src.host.bits;
                            auto& sarr = ls_obj(src.as_u32(), ctx.site);
                            auto& darr = ls_obj(dst.as_u32(), ctx.site);
                            for (uint32_t i = 0; i < cnt; ++i)
                                darr.elems.at(dst.aux + i) = sarr.elems.at(src.aux + i);
                            break;
                        }
                    }
                    if (r.owner == "Enumerable" && r.name == "TryGetSpan") {
                        // Return false so SegmentedArrayBuilder falls back to ICollection/enumerator paths cleanly
                        stack.push_back(LSVal::i32(0));
                        break;
                    }
                    if (r.owner == "Math") {
                        emit_svc(ins, "Math::" + r.name);
                        if (r.name == "Min") {
                            if (cargs[0].kind == LSValKind::I64 || cargs[1].kind == LSValKind::I64)
                                stack.push_back(LSVal::i64(static_cast<uint64_t>(std::min(static_cast<int64_t>(cargs[0].u64), static_cast<int64_t>(cargs[1].u64)))));
                            else
                                stack.push_back(LSVal::i32(std::min(cargs[0].as_i32(), cargs[1].as_i32())));
                            break;
                        }
                        if (r.name == "Max") {
                            if (cargs[0].kind == LSValKind::I64 || cargs[1].kind == LSValKind::I64)
                                stack.push_back(LSVal::i64(static_cast<uint64_t>(std::max(static_cast<int64_t>(cargs[0].u64), static_cast<int64_t>(cargs[1].u64)))));
                            else
                                stack.push_back(LSVal::i32(std::max(cargs[0].as_i32(), cargs[1].as_i32())));
                            break;
                        }
                        if (r.name == "Sqrt") {
                            stack.push_back(LSVal::f64(std::sqrt(cargs[0].as_f64())));
                            break;
                        }
                    }
                    if (r.owner == "Unsafe" && r.name == "NullRef") {
                        emit_svc(ins, "Unsafe::NullRef");
                        stack.push_back(LSVal::empty());
                        break;
                    }
                    if (r.owner == "String" && r.name == "get_Length") {
                        emit_svc(ins, "String::get_Length");
                        stack.push_back(LSVal::i32(static_cast<int32_t>(strings_.text(cargs[0].as_u32()).size())));
                        break;
                    }
                    if (r.owner == "String" && r.name == "EqualsHelper") {
                        emit_svc(ins, "String::EqualsHelper");
                        stack.push_back(LSVal::i32(strings_.text(cargs[0].as_u32()) == strings_.text(cargs[1].as_u32()) ? 1 : 0));
                        break;
                    }
                    if (r.owner == "ArgumentOutOfRangeException" && r.name == "ThrowIfNegative") {
                        emit_svc(ins, "ArgumentOutOfRangeException::ThrowIfNegative");
                        if (cargs[0].as_i32() < 0) {
                            const auto p = cargs[1].as_u32() ? strings_.text(cargs[1].as_u32()) : std::u16string{};
                            ls_throw_managed(ctx, mod.image, method, ins.il, "System.ArgumentOutOfRangeException", p, {});
                        }
                        break;
                    }
                    if (r.owner == "ArgumentOutOfRangeException" && r.name == "ThrowIfLessThan") {
                        emit_svc(ins, "ArgumentOutOfRangeException::ThrowIfLessThan");
                        if (cargs[0].as_i32() < cargs[1].as_i32()) {
                            const auto p = cargs[2].as_u32() ? strings_.text(cargs[2].as_u32()) : std::u16string{};
                            ls_throw_managed(ctx, mod.image, method, ins.il, "System.ArgumentOutOfRangeException", p, {});
                        }
                        break;
                    }
                    ctx.site.error(5, "unsupported call in linked LINQ IL");
                }
                default:
                    ctx.site.error(5, "unsupported opcode in linked LINQ IL");
                }
            } catch (const std::bad_alloc&) {
                throw;
            } catch (...) {
                // Search enclosing Finally / Fault clauses from innermost to outermost
                std::vector<uint32_t> handlers;
                for (uint32_t hi = 0; hi < fn.handlers.size(); ++hi) {
                    const auto& h = fn.handlers[hi];
                    if (h.catch_type) continue;
                    if (cur_pc >= h.begin && cur_pc < h.end) handlers.push_back(hi);
                }
                if (handlers.empty()) throw;
                stack.clear();
                pending_exc = std::current_exception();
                eh_unwinding = true;
                eh_leaving = false;
                eh_queue = std::move(handlers);
                eh_pos = 0;
                pc = fn.handlers[eh_queue[0]].handler;
            }
        }
        return LSVal::empty();
    }

    // Top-level entry from TypedSession::dispatch_call -> System.Linq.dll root method
    LSVal ls_invoke_root(Frame& frame, const Instruction& ins, Location site,
                         const LinkedLinqSetOps& g, uint32_t root_tok,
                         linq_setops::Elem e1, linq_setops::Elem e2, linq_setops::Elem er,
                         std::vector<LSVal> args) {
        if (frames_.size() >= depth_) site.error(7, "linked LINQ call depth limit");
        LSExecCtx ctx{g, site, false};
#ifdef NOVACLR_BCL_AUDIT
        const auto& root = g.linq->image.methods.at((root_tok & 0xffffffu) - 1);
        linked_event(frame, ins, g.linq->image, root, "enter");
        const auto finish = [&](const char* ev, uint32_t status) {
            linked_event(frame, ins, g.linq->image, root, ev);
            priority_trace(root.type.c_str(), root.name.c_str(), site.token, ins.il, status, root.token);
        };
        try {
#else
        (void)frame; (void)ins;
#endif
            const uint32_t avail_depth = depth_ - static_cast<uint32_t>(frames_.size());
            LSVal res = ls_run_body(ctx, false, root_tok, e1, e2, er, std::move(args), avail_depth);
#ifdef NOVACLR_BCL_AUDIT
            finish("return", 0x20000u);
#endif
            return res;
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            finish("unwind", 0x20001u);
            throw;
        }
#endif
    }

    void ls_push_array_result(Frame& frame, const LSVal& arr_val, linq_setops::Elem e, Location site) {
        const auto& ao = ls_obj(arr_val.as_u32(), site);
        if (e == linq_setops::Elem::Int) {
            if (ao.elems.empty()) {
                frame.stack.push_back({storage_.empty_array(), Kind::Array});
                return;
            }
            const auto id = storage_.array(static_cast<int32_t>(ao.elems.size()));
            for (size_t i = 0; i < ao.elems.size(); ++i)
                storage_.set_element(id, static_cast<int32_t>(i), ao.elems[i].as_i32());
            frame.stack.push_back({id, Kind::Array});
            return;
        }
        const auto id = strings_.new_array(static_cast<int32_t>(ao.elems.size()));
        for (size_t i = 0; i < ao.elems.size(); ++i)
            strings_.set_element(id, static_cast<int32_t>(i), ao.elems[i].as_u32());
        frame.stack.push_back({id, Kind::StringArray});
    }

    // Dispatch all linq_setops::operation calls (String, ValueTuple pairs, mixed Zip, IEnumerable/IEnumerator<string|pair>)
    void linq_setops_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                          Value receiver, const std::vector<Value>& args) {
        const auto* g = plan_.dependencies ? plan_.dependencies->linq_setops() : nullptr;
        if (!g) site.error(5, "linked LINQ set operations require System.Linq.dll");
        CallbackFrame op_guard(callbacks_, receiver, args);
        using A = linq_setops::Action;
        const A act = linq_setops::action(bound.id);
        const auto e = linq_setops::elem_code(bound.id);
        const uint8_t zf = linq_setops::zip_flags(bound.id);

        if (act == A::GetEnumerator) {
            site.nonnull(receiver);
            if ((receiver.kind == Kind::IoRecord || receiver.kind == Kind::IntEnumerable) &&
                (receiver.bits & linq_setops::handle_bit)) {
                const uint32_t oid = receiver.bits & ~linq_setops::handle_bit;
                const auto& o = ls_obj(oid, site);
                const uint32_t tok = ls_resolve_virtual(*g, o.kind, "GetEnumerator", 0);
                if (tok) {
                    LSVal cur = ls_invoke_root(frame, ins, site, *g, tok, o.elem, o.elem2, o.elem_res, {LSVal::obj(oid)});
                    const Type et = linq_setops::elem_enum_type(e);
                    frame.stack.push_back({cur.as_u32() | linq_setops::handle_bit, et.kind, et.token});
                    return;
                }
            }
            // Host sequence (StringArray, TextList, StringList, Object cursor) wrapped in HostEnumerator
            const LSVal wrapped = ls_wrap_host_sequence(receiver, e, site);
            LSExecCtx ctx{*g, site, true};
            const LSVal cur = ls_host_enumerator_open(ctx, *plan_.image, *frame.function->method, ins, wrapped.as_u32());
            const Type et = linq_setops::elem_enum_type(e);
            frame.stack.push_back({cur.as_u32() | linq_setops::handle_bit, et.kind, et.token});
            return;
        }
        if (act == A::GetCurrent) {
            site.nonnull(receiver);
            const uint32_t oid = receiver.bits & ~linq_setops::handle_bit;
            const auto& o = ls_obj(oid, site);
            const uint32_t tok = ls_resolve_virtual(*g, o.kind, "get_Current", 0);
            LSVal cur;
            if (tok) {
                cur = ls_invoke_root(frame, ins, site, *g, tok, o.elem, o.elem2, o.elem_res, {LSVal::obj(oid)});
            } else {
                LSExecCtx ctx{*g, site, true};
                cur = ls_host_enumerator_current(ctx, *plan_.image, *frame.function->method, ins, oid);
            }
            frame.stack.push_back(ls_to_host_elem(cur, e, site));
            return;
        }

        if (act == A::ZipTuple) {
            const auto e1 = (zf & 1u) ? linq_setops::Elem::String : linq_setops::Elem::Int;
            const auto e2 = (zf & 2u) ? linq_setops::Elem::String : linq_setops::Elem::Int;
            std::vector<LSVal> la = {ls_wrap_host_sequence(args[0], e1, site), ls_wrap_host_sequence(args[1], e2, site)};
            LSVal res = ls_invoke_root(frame, ins, site, *g, g->m_zip2, e1, e2, e, std::move(la));
            frame.stack.push_back(ls_unwrap_sequence(res, e, site));
            return;
        }
        if (act == A::ZipFunc) {
            const auto e1 = (zf & 1u) ? linq_setops::Elem::String : linq_setops::Elem::Int;
            const auto e2 = (zf & 2u) ? linq_setops::Elem::String : linq_setops::Elem::Int;
            const auto er = (zf & 4u) ? linq_setops::Elem::String : linq_setops::Elem::Int;
            std::vector<LSVal> la = {ls_wrap_host_sequence(args[0], e1, site),
                                     ls_wrap_host_sequence(args[1], e2, site),
                                     args[2].bits ? LSVal::host_val(args[2]) : LSVal::obj(0)};
            LSVal res = ls_invoke_root(frame, ins, site, *g, g->m_zip3, e1, e2, er, std::move(la));
            frame.stack.push_back(ls_unwrap_sequence(res, er, site));
            return;
        }
        if (act == A::Distinct || act == A::DistinctCmp) {
            std::vector<LSVal> la = {ls_wrap_host_sequence(args[0], e, site)};
            if (act == A::DistinctCmp) la.push_back(ls_wrap_comparer(args[1], e));
            LSVal res = ls_invoke_root(frame, ins, site, *g, act == A::Distinct ? g->m_distinct1 : g->m_distinct2,
                                       e, e, e, std::move(la));
            frame.stack.push_back(ls_unwrap_sequence(res, e, site));
            return;
        }
        if (act == A::Union || act == A::UnionCmp || act == A::Intersect || act == A::IntersectCmp ||
            act == A::Except || act == A::ExceptCmp) {
            const bool cmp = (act == A::UnionCmp || act == A::IntersectCmp || act == A::ExceptCmp);
            const uint32_t mtok = (act == A::Union) ? g->m_union1 : (act == A::UnionCmp) ? g->m_union2 :
                                  (act == A::Intersect) ? g->m_intersect1 : (act == A::IntersectCmp) ? g->m_intersect2 :
                                  (act == A::Except) ? g->m_except1 : g->m_except2;
            std::vector<LSVal> la = {ls_wrap_host_sequence(args[0], e, site), ls_wrap_host_sequence(args[1], e, site)};
            if (cmp) la.push_back(ls_wrap_comparer(args[2], e));
            LSVal res = ls_invoke_root(frame, ins, site, *g, mtok, e, e, e, std::move(la));
            frame.stack.push_back(ls_unwrap_sequence(res, e, site));
            return;
        }
        if (act == A::Concat) {
            std::vector<LSVal> la = {ls_wrap_host_sequence(args[0], e, site), ls_wrap_host_sequence(args[1], e, site)};
            LSVal res = ls_invoke_root(frame, ins, site, *g, g->m_concat, e, e, e, std::move(la));
            frame.stack.push_back(ls_unwrap_sequence(res, e, site));
            return;
        }
        if (act == A::Append || act == A::Prepend) {
            std::vector<LSVal> la = {ls_wrap_host_sequence(args[0], e, site), ls_from_host_elem(args[1], e, site)};
            LSVal res = ls_invoke_root(frame, ins, site, *g, act == A::Append ? g->m_append : g->m_prepend,
                                       e, e, e, std::move(la));
            frame.stack.push_back(ls_unwrap_sequence(res, e, site));
            return;
        }
        if (act == A::Empty) {
            LSVal res = ls_invoke_root(frame, ins, site, *g, g->m_empty, e, e, e, {});
            frame.stack.push_back(ls_unwrap_sequence(res, e, site));
            return;
        }
        if (act == A::ToArray) {
            LSVal res = ls_invoke_root(frame, ins, site, *g, g->m_to_array, e, e, e, {ls_wrap_host_sequence(args[0], e, site)});
            ls_push_array_result(frame, res, e, site);
            return;
        }
        if (act == A::Count || act == A::Any) {
            LSVal res = ls_invoke_root(frame, ins, site, *g, act == A::Count ? g->m_count : g->m_any,
                                       e, e, e, {ls_wrap_host_sequence(args[0], e, site)});
            frame.stack.push_back(Value::number(res.as_i32()));
            return;
        }
        if (act == A::TryGetNonEnumeratedCount) {
            int32_t out_cnt = 0;
            LSVal out_ref; out_ref.kind = LSValKind::RefOutI32; out_ref.u64 = reinterpret_cast<uintptr_t>(&out_cnt);
            LSVal res = ls_invoke_root(frame, ins, site, *g, g->m_try_non_enum_count, e, e, e,
                                       {ls_wrap_host_sequence(args[0], e, site), out_ref});
            write(args[1], Value::number(out_cnt), site);
            frame.stack.push_back(Value::number(res.as_i32()));
            return;
        }
        if (act >= A::First && act <= A::SingleOrDefaultVal) {
            const uint32_t mtok =
                act == A::First ? g->m_first : act == A::FirstOrDefault ? g->m_first_or_def1 :
                act == A::FirstOrDefaultVal ? g->m_first_or_def2 :
                act == A::Last ? g->m_last : act == A::LastOrDefault ? g->m_last_or_def1 :
                act == A::LastOrDefaultVal ? g->m_last_or_def2 :
                act == A::Single ? g->m_single : act == A::SingleOrDefault ? g->m_single_or_def1 :
                g->m_single_or_def2;
            std::vector<LSVal> la = {ls_wrap_host_sequence(args[0], e, site)};
            if (args.size() == 2) la.push_back(ls_from_host_elem(args[1], e, site));
            LSVal res = ls_invoke_root(frame, ins, site, *g, mtok, e, e, e, std::move(la));
            frame.stack.push_back(ls_to_host_elem(res, e, site));
            return;
        }
        site.error(5, "unsupported linked LINQ set operation");
    }

    // Dispatch Int32 LinqOp combinators (and consumers receiving a LinqSetOps handle) via System.Linq.dll IL.
    void linq_setops_int_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                              const std::vector<Value>& args) {
        const auto* g = plan_.dependencies ? plan_.dependencies->linq_setops() : nullptr;
        if (!g) site.error(5, "linked LINQ set operations require System.Linq.dll");
        CallbackFrame op_guard(callbacks_, {}, args);
        const auto op = static_cast<LinqOp>(bound.id);
        constexpr auto e = linq_setops::Elem::Int;

        if (op == LinqOp::Distinct) {
            LSVal res = ls_invoke_root(frame, ins, site, *g, g->m_distinct1, e, e, e, {ls_wrap_host_sequence(args[0], e, site)});
            frame.stack.push_back(ls_unwrap_sequence(res, e, site));
            return;
        }
        if (op == LinqOp::Union || op == LinqOp::Intersect || op == LinqOp::Except || op == LinqOp::Concat) {
            const uint32_t mtok = op == LinqOp::Union ? g->m_union1 :
                                  op == LinqOp::Intersect ? g->m_intersect1 :
                                  op == LinqOp::Except ? g->m_except1 : g->m_concat;
            LSVal res = ls_invoke_root(frame, ins, site, *g, mtok, e, e, e,
                                       {ls_wrap_host_sequence(args[0], e, site), ls_wrap_host_sequence(args[1], e, site)});
            frame.stack.push_back(ls_unwrap_sequence(res, e, site));
            return;
        }
        if (op == LinqOp::Append || op == LinqOp::Prepend) {
            LSVal res = ls_invoke_root(frame, ins, site, *g, op == LinqOp::Append ? g->m_append : g->m_prepend,
                                       e, e, e, {ls_wrap_host_sequence(args[0], e, site), LSVal::i32(args[1].integer())});
            frame.stack.push_back(ls_unwrap_sequence(res, e, site));
            return;
        }
        if (op == LinqOp::Zip) {
            LSVal res = ls_invoke_root(frame, ins, site, *g, g->m_zip3, e, e, e,
                                       {ls_wrap_host_sequence(args[0], e, site),
                                        ls_wrap_host_sequence(args[1], e, site),
                                        args[2].bits ? LSVal::host_val(args[2]) : LSVal::obj(0)});
            frame.stack.push_back(ls_unwrap_sequence(res, e, site));
            return;
        }
        if (op == LinqOp::ToArray) {
            LSVal res = ls_invoke_root(frame, ins, site, *g, g->m_to_array, e, e, e, {ls_wrap_host_sequence(args[0], e, site)});
            ls_push_array_result(frame, res, e, site);
            return;
        }
        if (op == LinqOp::Count || op == LinqOp::Any) {
            LSVal res = ls_invoke_root(frame, ins, site, *g, op == LinqOp::Count ? g->m_count : g->m_any,
                                       e, e, e, {ls_wrap_host_sequence(args[0], e, site)});
            frame.stack.push_back(Value::number(res.as_i32()));
            return;
        }
        if (op == LinqOp::TryGetNonEnumeratedCount) {
            int32_t out_cnt = 0;
            LSVal out_ref; out_ref.kind = LSValKind::RefOutI32; out_ref.u64 = reinterpret_cast<uintptr_t>(&out_cnt);
            LSVal res = ls_invoke_root(frame, ins, site, *g, g->m_try_non_enum_count, e, e, e,
                                       {ls_wrap_host_sequence(args[0], e, site), out_ref});
            write(args[1], Value::number(out_cnt), site);
            frame.stack.push_back(Value::number(res.as_i32()));
            return;
        }
        if (op == LinqOp::First || op == LinqOp::FirstOrDefault || op == LinqOp::Last ||
            op == LinqOp::LastOrDefault || op == LinqOp::Single || op == LinqOp::SingleOrDefault) {
            const uint32_t mtok =
                op == LinqOp::First ? g->m_first :
                op == LinqOp::FirstOrDefault ? (args.size() == 2 ? g->m_first_or_def2 : g->m_first_or_def1) :
                op == LinqOp::Last ? g->m_last :
                op == LinqOp::LastOrDefault ? (args.size() == 2 ? g->m_last_or_def2 : g->m_last_or_def1) :
                op == LinqOp::Single ? g->m_single :
                (args.size() == 2 ? g->m_single_or_def2 : g->m_single_or_def1);
            std::vector<LSVal> la = {ls_wrap_host_sequence(args[0], e, site)};
            if (args.size() == 2) la.push_back(LSVal::i32(args[1].integer()));
            LSVal res = ls_invoke_root(frame, ins, site, *g, mtok, e, e, e, std::move(la));
            frame.stack.push_back(Value::number(res.as_i32()));
            return;
        }
        site.error(5, "unsupported linked int LINQ operation");
    }

    // Direct foreach dispatch on IEnumerable<int> / IEnumerator<T> / IDisposable for LinqSetOps handles.
    void linq_setops_get_int_enumerator(Frame& frame, const Instruction& ins, Location site, Value receiver) {
        site.nonnull(receiver);
        const auto* g = plan_.dependencies ? plan_.dependencies->linq_setops() : nullptr;
        if (g && receiver.kind == Kind::IntEnumerable && (receiver.bits & linq_setops::handle_bit)) {
            const uint32_t oid = receiver.bits & ~linq_setops::handle_bit;
            const auto& o = ls_obj(oid, site);
            const uint32_t tok = ls_resolve_virtual(*g, o.kind, "GetEnumerator", 0);
            if (tok) {
                LSVal cur = ls_invoke_root(frame, ins, site, *g, tok, o.elem, o.elem2, o.elem_res, {LSVal::obj(oid)});
                frame.stack.push_back({cur.as_u32() | linq_setops::handle_bit, Kind::IntMap, map_element_iterator});
                return;
            }
        }
        // Fallback for Array / IntList / legacy IntQueries / Object cursor when foreach iterates IEnumerable<int>
        const LSVal wrapped = ls_wrap_host_sequence(receiver, linq_setops::Elem::Int, site);
        const LinkedLinqSetOps dummy{};
        LSExecCtx ctx{g ? *g : dummy, site, true};
        const LSVal cur = ls_host_enumerator_open(ctx, *plan_.image, *frame.function->method, ins, wrapped.as_u32());
        frame.stack.push_back({cur.as_u32() | linq_setops::handle_bit, Kind::IntMap, map_element_iterator});
    }

    void linq_setops_step(Frame& frame, const Instruction& ins, Location site, Value receiver, bool reset) {
        site.nonnull(receiver);
        if (reset) site.error(6, "System.NotSupportedException");
        const uint32_t oid = receiver.bits & ~linq_setops::handle_bit;
        const auto& o = ls_obj(oid, site);
        const auto* g = plan_.dependencies ? plan_.dependencies->linq_setops() : nullptr;
        if (g) {
            const uint32_t tok = ls_resolve_virtual(*g, o.kind, "MoveNext", 0);
            if (tok) {
                LSVal res = ls_invoke_root(frame, ins, site, *g, tok, o.elem, o.elem2, o.elem_res, {LSVal::obj(oid)});
                frame.stack.push_back(Value::number(res.as_i32()));
                return;
            }
        }
        const LinkedLinqSetOps dummy{};
        LSExecCtx ctx{g ? *g : dummy, site, true};
        LSVal res = ls_host_enumerator_move(ctx, *plan_.image, *frame.function->method, ins, oid);
        frame.stack.push_back(Value::number(res.as_i32()));
    }

    void linq_setops_int_current(Frame& frame, const Instruction& ins, Location site, Value receiver) {
        site.nonnull(receiver);
        const uint32_t oid = receiver.bits & ~linq_setops::handle_bit;
        const auto& o = ls_obj(oid, site);
        const auto* g = plan_.dependencies ? plan_.dependencies->linq_setops() : nullptr;
        if (g) {
            const uint32_t tok = ls_resolve_virtual(*g, o.kind, "get_Current", 0);
            if (tok) {
                LSVal res = ls_invoke_root(frame, ins, site, *g, tok, o.elem, o.elem2, o.elem_res, {LSVal::obj(oid)});
                frame.stack.push_back(Value::number(res.as_i32()));
                return;
            }
        }
        const LinkedLinqSetOps dummy{};
        LSExecCtx ctx{g ? *g : dummy, site, true};
        LSVal res = ls_host_enumerator_current(ctx, *plan_.image, *frame.function->method, ins, oid);
        frame.stack.push_back(Value::number(res.as_i32()));
    }

    void linq_setops_dispose(Frame& frame, const Instruction& ins, Location site, Value receiver) {
        if (!receiver.bits) return;
        const uint32_t oid = receiver.bits & ~linq_setops::handle_bit;
        const auto& o = ls_obj(oid, site);
        const auto* g = plan_.dependencies ? plan_.dependencies->linq_setops() : nullptr;
        if (g) {
            const uint32_t tok = ls_resolve_virtual(*g, o.kind, "Dispose", 0);
            if (tok) {
                (void)ls_invoke_root(frame, ins, site, *g, tok, o.elem, o.elem2, o.elem_res, {LSVal::obj(oid)});
                return;
            }
        }
        const LinkedLinqSetOps dummy{};
        LSExecCtx ctx{g ? *g : dummy, site, true};
        ls_host_enumerator_dispose(ctx, *plan_.image, *frame.function->method, ins, oid);
    }

#endif  // NOVACLR_LINQ_SETOPS_EXECUTE
