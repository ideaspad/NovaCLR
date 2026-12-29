// Included in novaclr::vm by managed_calls.cpp.
// Binds and verifies the original .NET 10.0.14 System.Private.CoreLib.dll IL
// call graph for System.TimeSpan formatting and parsing.
namespace typed {

bool LinkedTimeSpanText::candidate(const Call& call) noexcept {
    if (call.builtin != Builtin::TimeValue) return false;
    const auto& p = call.signature.parameters;
    if (call.signature.instance) {
        if (call.owner != Type{Kind::TimeSpan}) return false;
        if (call.signature.result == Type{Kind::String}) {
            if (p.empty()) return true;
            if (p.size() == 1 && p[0] == Type{Kind::String}) return true;
            if (p.size() == 2 && p[0] == Type{Kind::String} && p[1] == Type{Kind::InvariantCulture}) return true;
            return false;
        }
        if (call.signature.result == Type{Kind::I32} && p.size() == 4 &&
            (p[0] == Type{Kind::CharSpan} || p[0] == Type{Kind::ByteSpan}) &&
            p[1] == Type{Kind::ByRef} && p[2] == Type{Kind::ReadOnlyCharSpan} &&
            p[3] == Type{Kind::InvariantCulture}) {
            return true;
        }
        return false;
    }
    if (call.owner != Type{}) return false;
    if (call.signature.result == Type{Kind::TimeSpan} && !p.empty() &&
        (p[0] == Type{Kind::String} || p[0] == Type{Kind::ReadOnlyCharSpan})) {
        return true;
    }
    if (call.signature.result == Type{Kind::I32} && p.size() >= 2 &&
        p.back() == Type{Kind::TimeSpanAddress} &&
        (p[0] == Type{Kind::String} || p[0] == Type{Kind::ReadOnlyCharSpan})) {
        return true;
    }
    return false;
}

}  // namespace typed

namespace {
namespace timespan_text {

using Graph = typed::LinkedTimeSpanText;
using Body = Graph::Body;
using Step = Graph::Step;
using FieldId = Graph::FieldId;
using TypeKind = Graph::TypeKind;
using ServiceOp = Graph::ServiceOp;
using LocalKind = Graph::LocalKind;
using EntryKind = Graph::EntryKind;
using E = metadata::ElementType;
using Node = metadata::TypeNode;

constexpr uint32_t mask = 0x00ffffffu;
constexpr size_t max_bodies = 192;
constexpr size_t max_graph_bytes = 65536;

void require(bool ok, const char* reason) {
    if (!ok) throw ParseError{5, 0, reason};
}

std::string full_typedef_name(const metadata::Tables& t, uint32_t td_token) {
    const auto rid = td_token & mask;
    require((td_token >> 24) == 2 && rid && rid <= t.count(2), "invalid CoreLib TypeDef token");
    const auto name = std::string(t.string(t.get(2, rid, 1)));
    const auto ns = std::string(t.string(t.get(2, rid, 2)));
    const auto flags = t.get(2, rid, 0) & 7u;
    if (flags >= 2u) {
        uint32_t enc = 0;
        for (uint32_t i = 1; i <= t.count(41); ++i) {
            if (t.get(41, i, 0) == rid) {
                enc = t.get(41, i, 1);
                break;
            }
        }
        require(enc && enc <= t.count(2), "missing CoreLib enclosing type");
        return full_typedef_name(t, 0x02000000u | enc) + "+" + name;
    }
    return ns.empty() ? name : (ns + "." + name);
}

uint32_t find_typedef(const metadata::Tables& t, std::string_view ns, std::string_view name) {
    uint32_t found = 0;
    for (uint32_t i = 1; i <= t.count(2); ++i) {
        if ((t.get(2, i, 0) & 7u) >= 2u) continue;
        if (t.string(t.get(2, i, 1)) == name && t.string(t.get(2, i, 2)) == ns) {
            require(!found, "ambiguous CoreLib TypeDef");
            found = 0x02000000u | i;
        }
    }
    require(found != 0, "missing required CoreLib TypeDef");
    return found;
}

uint32_t find_nested_typedef(const metadata::Tables& t, uint32_t enclosing_td, std::string_view name) {
    const auto enc_rid = enclosing_td & mask;
    uint32_t found = 0;
    for (uint32_t i = 1; i <= t.count(41); ++i) {
        if (t.get(41, i, 1) != enc_rid) continue;
        const auto nested_rid = t.get(41, i, 0);
        if (t.string(t.get(2, nested_rid, 1)) == name) {
            require(!found, "ambiguous CoreLib nested TypeDef");
            found = 0x02000000u | nested_rid;
        }
    }
    require(found != 0, "missing required CoreLib nested TypeDef");
    return found;
}

std::vector<uint8_t> read_rva_field(const metadata::PeView& pe, const metadata::Tables& t,
                                    uint32_t field_token, size_t expected_size) {
    const auto rid = field_token & mask;
    require((field_token >> 24) == 4 && rid && rid <= t.count(4), "invalid CoreLib RVA field token");
    uint32_t rva = 0;
    size_t row_off = 0;
    for (uint32_t i = 1; i <= t.count(29); ++i) {
        if (t.get(29, i, 1) == rid) {
            rva = t.get(29, i, 0);
            row_off = t.offset(29, i, 0);
            break;
        }
    }
    require(rva != 0, "missing FieldRVA for CoreLib table");
    const auto range = pe.map_payload_rva(rva, row_off, "invalid CoreLib FieldRVA");
    require(range.size >= expected_size, "truncated CoreLib RVA static data");
    const auto* base = pe.bytes().data() + range.offset;
    return std::vector<uint8_t>(base, base + expected_size);
}

struct Binder {
    const typed::Module& core;
    const metadata::PeView& pe;
    const metadata::Tables& t;
    const metadata::UserStringHeap us;
    metadata::MethodSignatureReader reader;
    Graph& graph;

    uint32_t td_time_span = 0;
    uint32_t td_ts_format = 0;
    uint32_t td_ts_parse = 0;
    uint32_t td_dt_format = 0;
    uint32_t td_fl = 0;
    uint32_t td_tok = 0;
    uint32_t td_tz = 0;
    uint32_t td_raw = 0;
    uint32_t td_res = 0;
    uint32_t td_sp = 0;
    uint32_t td_vlb = 0;
    uint32_t td_vsb = 0;
    uint32_t td_span = 0;
    uint32_t td_rospan = 0;
    uint32_t td_nullable = 0;
    uint32_t td_string = 0;
    uint32_t td_char = 0;
    uint32_t td_byte = 0;
    uint32_t td_dtfi = 0;
    uint32_t td_culture = 0;
    uint32_t td_ifp = 0;
    uint32_t td_styles = 0;
    uint32_t td_value_tuple2 = 0;

    std::map<std::pair<uint32_t, uint8_t>, uint32_t> body_map;
    std::map<std::u16string, uint32_t> literal_map;
    std::vector<Body>& bodies;
    std::vector<std::u16string>& literals;
    std::vector<uint8_t>& two_digits_bytes;
    std::vector<uint8_t>& pow10_table;
    std::vector<uint8_t>& count_digits_table;
    size_t& bytes;

    Binder(const typed::Module& c, Graph& g, std::vector<Body>& b,
           std::vector<std::u16string>& l, std::vector<uint8_t>& d2,
           std::vector<uint8_t>& p10, std::vector<uint8_t>& cd, size_t& by)
        : core(c), pe(c.pe), t(c.tables), us(c.pe), reader(c.pe, c.tables), graph(g),
          bodies(b), literals(l), two_digits_bytes(d2), pow10_table(p10),
          count_digits_table(cd), bytes(by) {
        td_time_span = find_typedef(t, "System", "TimeSpan");
        td_ts_format = find_typedef(t, "System.Globalization", "TimeSpanFormat");
        td_ts_parse = find_typedef(t, "System.Globalization", "TimeSpanParse");
        td_dt_format = find_typedef(t, "System", "DateTimeFormat");
        td_fl = find_nested_typedef(t, td_ts_format, "FormatLiterals");
        td_tok = find_nested_typedef(t, td_ts_parse, "TimeSpanToken");
        td_tz = find_nested_typedef(t, td_ts_parse, "TimeSpanTokenizer");
        td_raw = find_nested_typedef(t, td_ts_parse, "TimeSpanRawInfo");
        td_res = find_nested_typedef(t, td_ts_parse, "TimeSpanResult");
        td_sp = find_nested_typedef(t, td_ts_parse, "StringParser");
        td_vlb = find_typedef(t, "System.Collections.Generic", "ValueListBuilder`1");
        td_vsb = find_typedef(t, "System.Text", "ValueStringBuilder");
        td_span = find_typedef(t, "System", "Span`1");
        td_rospan = find_typedef(t, "System", "ReadOnlySpan`1");
        td_nullable = find_typedef(t, "System", "Nullable`1");
        td_string = find_typedef(t, "System", "String");
        td_char = find_typedef(t, "System", "Char");
        td_byte = find_typedef(t, "System", "Byte");
        td_dtfi = find_typedef(t, "System.Globalization", "DateTimeFormatInfo");
        td_culture = find_typedef(t, "System.Globalization", "CultureInfo");
        td_ifp = find_typedef(t, "System", "IFormatProvider");
        td_styles = find_typedef(t, "System.Globalization", "TimeSpanStyles");
        td_value_tuple2 = find_typedef(t, "System", "ValueTuple`2");

        // Verify System.TimeSpan layout: single Int64 instance field _ticks.
        const auto row = td_time_span & mask;
        const auto fstart = t.get(2, row, 4);
        const auto fend = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
        uint32_t instance_fields = 0;
        for (uint32_t f = fstart; f < fend; ++f) {
            if (t.get(4, f, 0) & 0x10u) continue;
            ++instance_fields;
            require(t.string(t.get(4, f, 1)) == "_ticks", "unexpected TimeSpan instance field name");
            const auto sig = t.blob(t.get(4, f, 2));
            require(sig.size == 2 && core.image.bytes[sig.offset] == 0x06u &&
                    core.image.bytes[sig.offset + 1] == 0x0au, "unexpected TimeSpan._ticks type");
        }
        require(instance_fields == 1, "unexpected TimeSpan instance field count");
    }

    uint32_t intern_literal(const std::u16string& s) {
        const auto it = literal_map.find(s);
        if (it != literal_map.end()) return it->second;
        const auto id = static_cast<uint32_t>(literals.size());
        literals.push_back(s);
        literal_map.emplace(s, id);
        return id;
    }

    uint32_t intern_resource(std::string_view getter_name) {
        require(getter_name.size() > 4 && getter_name.substr(0, 4) == "get_", "unexpected SR getter");
        const auto key_ascii = getter_name.substr(4);
        std::u16string key;
        key.reserve(key_ascii.size());
        for (const char ch : key_ascii) key.push_back(static_cast<char16_t>(static_cast<unsigned char>(ch)));
        try {
            const auto text = typed::linked_resource(core, key);
            return intern_literal(text);
        } catch (const typed::StorageError& e) {
            throw ParseError{5, 0, e.reason};
        }
    }

    uint8_t resolve_char_arg(const Node& n, uint8_t parent_char) const {
        if (n.kind == E::Char) return 2;
        if (n.kind == E::U1) return 1;
        if (n.kind == E::I4 || n.kind == E::U4) return 4;
        if (n.kind == E::I8 || n.kind == E::U8) return 8;
        if ((n.kind == E::MethodVar || n.kind == E::Var) && n.variable == 0) return parent_char;
        return 0;
    }

    void inspect_member_ref(uint32_t mr_token, std::string& owner_name, std::string& member_name,
                            uint8_t parent_char, uint8_t& elem_size) const {
        const auto rid = mr_token & mask;
        require((mr_token >> 24) == 10 && rid && rid <= t.count(10), "invalid CoreLib MemberRef");
        member_name = std::string(t.string(t.get(10, rid, 1)));
        const auto parent = t.get(10, rid, 0);
        const auto pt = parent & 7u;
        const auto prid = parent >> 3;
        elem_size = 0;
        if (pt == 0) {
            owner_name = full_typedef_name(t, 0x02000000u | prid);
            return;
        }
        require(pt == 4 && prid && prid <= t.count(27), "unsupported CoreLib MemberRef parent");
        const auto spec = metadata::read_type_spec(pe, t, 0x1b000000u | prid, {2, 2}).type;
        require(spec.kind == E::GenericInst && !spec.children.empty(), "expected generic TypeSpec parent");
        const auto& head = spec.children[0];
        require((head.kind == E::ValueType || head.kind == E::Class) && (head.type_token >> 24) == 2,
                "expected CoreLib TypeDef generic head");
        owner_name = full_typedef_name(t, head.type_token);
        if (spec.children.size() >= 2) {
            elem_size = resolve_char_arg(spec.children[1], parent_char);
        }
    }

    const Method& find_method_on(uint32_t td_token, std::string_view name,
                                 metadata::FileRange mr_sig) const {
        const auto row = td_token & mask;
        const auto start = t.get(2, row, 5);
        const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
        const uint8_t* want = core.image.bytes.data() + mr_sig.offset;
        for (uint32_t i = start; i < end; ++i) {
            if (t.string(t.get(6, i, 3)) != name) continue;
            const auto& m = core.image.methods.at(i - 1);
            if (m.signature_size == mr_sig.size &&
                std::equal(want, want + mr_sig.size, core.image.bytes.data() + m.signature_offset)) {
                return m;
            }
        }
        require(false, "missing CoreLib method for generic MemberRef");
        return core.image.methods.front();
    }

    TypeKind classify_type_token(uint32_t token, uint8_t char_size) const {
        const auto tbl = token >> 24;
        const auto rid = token & mask;
        if (tbl == 2) {
            if (token == td_char) return TypeKind::Char;
            if (token == td_byte) return TypeKind::Byte;
            if (token == td_string) return TypeKind::String;
            if (token == td_time_span) return TypeKind::TimeSpan;
            if (token == td_fl) return TypeKind::FormatLiterals;
            if (token == td_tok) return TypeKind::TimeSpanToken;
            if (token == td_tz) return TypeKind::TimeSpanTokenizer;
            if (token == td_raw) return TypeKind::TimeSpanRawInfo;
            if (token == td_res) return TypeKind::TimeSpanResult;
            if (token == td_sp) return TypeKind::StringParser;
            if (token == td_vsb) return TypeKind::ValueStringBuilder;
            require(false, "unsupported CoreLib TypeDef operand in TimeSpan text");
        }
        if (tbl == 4) {
            const auto sig = t.blob(t.get(4, rid, 2));
            require(sig.size >= 3, "invalid ldtoken RVA field");
            const auto name = t.string(t.get(4, rid, 1));
            require(!name.empty(), "invalid ldtoken field name");
            // FieldSig: 0x06, 0x11 (ELEMENT_TYPE_VALUETYPE), compressed TypeDefOrRef coded token.
            const uint8_t* p = core.image.bytes.data() + sig.offset;
            const uint8_t* end = p + sig.size;
            if (p[0] == 0x06u && p[1] == 0x11u) {
                p += 2;
                uint32_t coded = 0;
                if (p < end) {
                    const uint8_t b0 = *p++;
                    if ((b0 & 0x80u) == 0u) coded = b0;
                    else if ((b0 & 0xc0u) == 0x80u && p < end) coded = ((uint32_t{b0 & 0x3fu}) << 8) | *p++;
                    else if ((b0 & 0xe0u) == 0xc0u && p + 2 < end) {
                        coded = ((uint32_t{b0 & 0x1fu}) << 24) | (uint32_t{p[0]} << 16) | (uint32_t{p[1]} << 8) | p[2];
                    }
                }
                if ((coded & 3u) == 0u) {
                    const uint32_t ftd_rid = coded >> 2;
                    for (uint32_t i = 1; i <= t.count(15); ++i) {
                        if (t.get(15, i, 2) == ftd_rid) {
                            const auto csz = t.get(15, i, 1);
                            if (csz == 32) return TypeKind::RvaPow10;
                            if (csz == 256) return TypeKind::RvaCountDigits;
                        }
                    }
                }
            }
            require(false, "unrecognized RVA table field in TimeSpan text");
        }
        if (tbl == 27) {
            const auto spec = metadata::read_type_spec(pe, t, token, {2, 2}).type;
            if ((spec.kind == E::MethodVar || spec.kind == E::Var) && spec.variable == 0) {
                require(char_size == 1 || char_size == 2, "unresolved TChar TypeSpec");
                return TypeKind::TChar;
            }
            if (spec.kind == E::GenericInst && spec.children.size() == 2) {
                const auto hd = spec.children[0].type_token;
                const auto& arg = spec.children[1];
                if (hd == td_span) return TypeKind::SpanTChar;
                if (hd == td_rospan) {
                    if (arg.kind == E::Char) return TypeKind::ReadOnlySpanChar;
                    return TypeKind::ReadOnlySpanTChar;
                }
                if (hd == td_vlb) return TypeKind::ValueListBuilder;
                if (hd == td_nullable && arg.kind == E::Char) return TypeKind::NullableChar;
            }
        }
        require(false, "unsupported CoreLib TypeSpec operand in TimeSpan text");
        return TypeKind::None;
    }

    LocalKind classify_local(const Node& node) const {
        if (node.kind == E::ValueType) {
            if (node.type_token == td_fl) return LocalKind::FormatLiterals;
            if (node.type_token == td_tok) return LocalKind::TimeSpanToken;
            if (node.type_token == td_tz) return LocalKind::TimeSpanTokenizer;
            if (node.type_token == td_raw) return LocalKind::TimeSpanRawInfo;
            if (node.type_token == td_res) return LocalKind::TimeSpanResult;
            if (node.type_token == td_sp) return LocalKind::StringParser;
            if (node.type_token == td_vsb) return LocalKind::ValueStringBuilder;
        }
        if (node.kind == E::GenericInst && !node.children.empty()) {
            const auto hd = node.children[0].type_token;
            if (hd == td_vlb) return LocalKind::ValueListBuilder;
            if (hd == td_span) return LocalKind::Span;
            if (hd == td_rospan) return LocalKind::ReadOnlySpan;
            if (hd == td_value_tuple2) return LocalKind::Tuple2;
            if (hd == td_nullable && node.children.size() == 2 && node.children[1].kind == E::Char)
                return LocalKind::NullableChar;
        }
        return LocalKind::Scalar;
    }

    FieldId classify_field(uint32_t token, uint8_t char_size) {
        const auto tbl = token >> 24;
        const auto rid = token & mask;
        std::string owner, name;
        if (tbl == 4) {
            require(rid && rid <= t.count(4), "invalid CoreLib FieldDef");
            const auto it = core.owners.find(token);
            require(it != core.owners.end(), "missing FieldDef owner");
            owner = full_typedef_name(t, it->second);
            name = std::string(t.string(t.get(4, rid, 1)));
        } else if (tbl == 10) {
            uint8_t esz = 0;
            inspect_member_ref(token, owner, name, char_size, esz);
        } else {
            require(false, "unsupported CoreLib field token");
        }
        if (owner == "System.TimeSpan" && name == "_ticks") return FieldId::TimeSpan_Ticks;
        if (owner == "System.Collections.Generic.ValueListBuilder`1") {
            if (name == "_span") return FieldId::Vlb_Span;
            if (name == "_arrayFromPool") return FieldId::Vlb_Array;
            if (name == "_pos") return FieldId::Vlb_Pos;
        }
        if (owner == "System.ValueTuple`2") {
            if (name == "Item1") return FieldId::Tuple_Item1;
            if (name == "Item2") return FieldId::Tuple_Item2;
        }
        if (owner == "System.String" && name == "Empty") return FieldId::String_Empty;
        if (owner == "System.DateTimeFormat") {
            if (name == "InvariantFormatInfo") return FieldId::Dtf_InvariantInfo;
            if (name == "s_invariantAbbreviatedMonthNames") return FieldId::Dtf_AbbrevMonths;
            if (name == "s_invariantAbbreviatedDayNames") return FieldId::Dtf_AbbrevDays;
            if (name == "fixedNumberFormats") return FieldId::Dtf_FixedNumberFormats;
        }
        if (owner == "System.Globalization.TimeSpanFormat") {
            if (name == "PositiveInvariantFormatLiterals") return FieldId::Tsf_PosInvariant;
            if (name == "NegativeInvariantFormatLiterals") return FieldId::Tsf_NegInvariant;
        }
        if (owner == "System.Globalization.DateTimeFormatInfo") {
            if (name == "_decimalSeparator") return FieldId::Dtfi_DecSep;
            if (name == "_decimalSeparatorUtf8") return FieldId::Dtfi_DecSepUtf8;
            if (name == "_fullTimeSpanPositivePattern") return FieldId::Dtfi_FullTsPos;
            if (name == "_fullTimeSpanNegativePattern") return FieldId::Dtfi_FullTsNeg;
        }
        if (owner == "System.ArgumentException" && name == "_paramName") return FieldId::ArgEx_ParamName;
        if (owner == "System.Globalization.TimeSpanFormat+FormatLiterals") {
            if (name == "AppCompatLiteral") return FieldId::Fl_AppCompat;
            if (name == "dd") return FieldId::Fl_dd;
            if (name == "hh") return FieldId::Fl_hh;
            if (name == "mm") return FieldId::Fl_mm;
            if (name == "ss") return FieldId::Fl_ss;
            if (name == "ff") return FieldId::Fl_ff;
            if (name == "_literals") return FieldId::Fl_Literals;
        }
        if (owner == "System.Globalization.TimeSpanParse+TimeSpanToken") {
            if (name == "_ttt") return FieldId::Tok_ttt;
            if (name == "_num") return FieldId::Tok_num;
            if (name == "_zeroes") return FieldId::Tok_zeroes;
            if (name == "_sep") return FieldId::Tok_sep;
        }
        if (owner == "System.Globalization.TimeSpanParse+TimeSpanTokenizer") {
            if (name == "_value") return FieldId::Tz_value;
            if (name == "_pos") return FieldId::Tz_pos;
        }
        if (owner == "System.Globalization.TimeSpanParse+TimeSpanRawInfo") {
            if (name == "_lastSeenTTT") return FieldId::Raw_lastSeenTTT;
            if (name == "_tokenCount") return FieldId::Raw_tokenCount;
            if (name == "_sepCount") return FieldId::Raw_sepCount;
            if (name == "_numCount") return FieldId::Raw_numCount;
            if (name == "_posLoc") return FieldId::Raw_posLoc;
            if (name == "_negLoc") return FieldId::Raw_negLoc;
            if (name == "_posLocInit") return FieldId::Raw_posLocInit;
            if (name == "_negLocInit") return FieldId::Raw_negLocInit;
            if (name == "_fullPosPattern") return FieldId::Raw_fullPosPattern;
            if (name == "_fullNegPattern") return FieldId::Raw_fullNegPattern;
            if (name == "_numbers0") return FieldId::Raw_numbers0;
            if (name == "_numbers1") return FieldId::Raw_numbers1;
            if (name == "_numbers2") return FieldId::Raw_numbers2;
            if (name == "_numbers3") return FieldId::Raw_numbers3;
            if (name == "_numbers4") return FieldId::Raw_numbers4;
            if (name == "_literals0") return FieldId::Raw_literals0;
            if (name == "_literals1") return FieldId::Raw_literals1;
            if (name == "_literals2") return FieldId::Raw_literals2;
            if (name == "_literals3") return FieldId::Raw_literals3;
            if (name == "_literals4") return FieldId::Raw_literals4;
            if (name == "_literals5") return FieldId::Raw_literals5;
        }
        if (owner == "System.Globalization.TimeSpanParse+TimeSpanResult") {
            if (name == "parsedTimeSpan") return FieldId::Res_parsedTimeSpan;
            if (name == "_throwOnFailure") return FieldId::Res_throwOnFailure;
            if (name == "_originalTimeSpanString") return FieldId::Res_originalString;
        }
        if (owner == "System.Globalization.TimeSpanParse+StringParser") {
            if (name == "_str") return FieldId::Sp_str;
            if (name == "_ch") return FieldId::Sp_ch;
            if (name == "_pos") return FieldId::Sp_pos;
        }
        if (owner == "<PrivateImplementationDetails>" && tbl == 4) {
            const auto data = read_rva_field(pe, t, token, 200);
            if (two_digits_bytes.empty()) two_digits_bytes = data;
            else require(two_digits_bytes == data, "inconsistent TwoDigitsBytes RVA");
            return FieldId::Rva_TwoDigitsBytes;
        }
        require(false, "unsupported CoreLib field in TimeSpan text graph");
        return FieldId::None;
    }

    static bool should_inline_body(std::string_view owner, std::string_view name) {
        if (owner == "System.TimeSpan") {
            return name == ".ctor" || name == "get_Ticks" || name == "ValidateStyles" ||
                   name == "ToString" || name == "TryFormat" || name == "Parse" ||
                   name == "TryParse" || name == "ParseExact" || name == "TryParseExact";
        }
        if (owner.rfind("System.Globalization.TimeSpanFormat", 0) == 0 ||
            owner.rfind("System.Globalization.TimeSpanParse", 0) == 0) {
            return true;
        }
        if (owner == "System.DateTimeFormat") {
            return name == "FormatDigits" || name == "FormatFraction" ||
                   name == "ParseRepeatPattern" || name == "ParseQuoteString" ||
                   name == "ParseNextChar" || name == "AppendChar" || name == "AppendString" ||
                   name == ".cctor";
        }
        if (owner == "System.DateTimeParse" && name == "TryParseQuoteString") return true;
        if (owner == "System.Globalization.DateTimeFormatInfo") {
            return name == "DecimalSeparatorTChar" ||
                   name == "get_FullTimeSpanPositivePattern" ||
                   name == "get_FullTimeSpanNegativePattern";
        }
        if (owner == "System.Number") {
            return name == "WriteTwoDigits" || name == "WriteFourDigits" || name == "WriteDigits" ||
                   name == "UInt32ToDecChars" || name == "GetTwoDigitsBytesRef" ||
                   name == "get_TwoDigitsCharsAsBytes" || name == "get_TwoDigitsBytes";
        }
        if (owner == "System.Buffers.Text.FormattingHelpers") {
            return name == "CountDigits" || name == "CountDecimalTrailingZeros";
        }
        if (owner == "System.Math") return name == "Min" || name == "Max" || name == "DivRem";
        if (owner == "System.Char") return name == "IsAscii" || name == "IsAsciiDigit" || name == "IsBetween";
        if (owner == "System.String" && name == "IsNullOrEmpty") return true;
        if (owner == "System.Collections.Generic.ValueListBuilder`1") return true;
        if (owner == "System.FormatException" && name == ".ctor") return true;
        if (owner == "System.OverflowException" && name == ".ctor") return true;
        if (owner == "System.ArgumentException" && name == ".ctor") return true;
        if (owner == "System.ArgumentNullException" &&
            (name == ".ctor" || name == "Throw" || name == "ThrowIfNull")) return true;
        if (owner == "System.ThrowHelper" &&
            (name == "GetArgumentName" || name == "ThrowArgumentNullException" ||
             name == "ThrowArgumentException_InvalidTimeSpanStyles" ||
             name == "ThrowFormatException_BadFormatSpecifier")) return true;
        return false;
    }

    Step bind_call_step(const typed::Instruction& ins, uint8_t parent_char) {
        Step step;
        const auto tok = ins.operand;
        const auto tbl = tok >> 24;
        const auto rid = tok & mask;

        if (ins.constraint) {
            const auto ctype = classify_type_token(ins.constraint, parent_char);
            if (tbl == 6) {
                const auto& m = core.image.methods.at(rid - 1);
                if (full_typedef_name(t, core.owners.at(m.token)) == "System.Object" &&
                    m.name == "ToString" &&
                    (ctype == TypeKind::ReadOnlySpanChar || ctype == TypeKind::ReadOnlySpanTChar)) {
                    step.kind = Step::Kind::Service;
                    step.service = ServiceOp::RoSpan_ToString;
                    step.target = &m;
                    return step;
                }
            }
            if (tbl == 10 || tbl == 43) {
                uint32_t mr_tok = tok;
                if (tbl == 43) {
                    const auto spec = metadata::read_method_spec(pe, t, tok, {2, 2});
                    mr_tok = spec.method_token;
                }
                std::string owner, name;
                uint8_t esz = 0;
                inspect_member_ref(mr_tok, owner, name, parent_char, esz);
                if (ctype == TypeKind::TChar &&
                    ((owner == "System.IUtfChar`1" && name == "CastFrom") ||
                     (owner == "System.Numerics.INumberBase`1" && name == "CreateTruncating"))) {
                    step.kind = Step::Kind::Service;
                    step.service = ServiceOp::UtfChar_CastFrom;
                    step.arg_size = parent_char;
                    return step;
                }
            }
            require(false, "unsupported constrained call in TimeSpan text graph");
        }

        if (tbl == 6) {
            require(rid && rid <= core.image.methods.size(), "invalid CoreLib MethodDef call");
            const auto& m = core.image.methods.at(rid - 1);
            const auto owner = full_typedef_name(t, core.owners.at(m.token));
            return bind_resolved_method(m, owner, m.name, 0, parent_char);
        }

        if (tbl == 43) {
            const auto spec = metadata::read_method_spec(pe, t, tok, {2, 2});
            require((spec.method_token >> 24) == 6, "expected CoreLib MethodDef inside MethodSpec");
            const auto mrid = spec.method_token & mask;
            require(mrid && mrid <= core.image.methods.size(), "invalid CoreLib MethodSpec target");
            const auto& m = core.image.methods.at(mrid - 1);
            const auto owner = full_typedef_name(t, core.owners.at(m.token));
            uint8_t child_char = 0;
            if (!spec.arguments.empty()) {
                child_char = resolve_char_arg(spec.arguments[0], parent_char);
                if (owner == "System.Runtime.CompilerServices.Unsafe" && m.name == "BitCast" && spec.arguments.size() == 2) {
                    const auto& dst = spec.arguments[1];
                    if (dst.kind == E::GenericInst && dst.children.size() == 2)
                        child_char = resolve_char_arg(dst.children[1], parent_char);
                }
            }
            return bind_resolved_method(m, owner, m.name, child_char, parent_char);
        }

        if (tbl == 10) {
            std::string owner, name;
            uint8_t esz = 0;
            inspect_member_ref(tok, owner, name, parent_char, esz);
            const auto mr_sig = t.blob(t.get(10, rid, 2));
            if (owner == "System.Collections.Generic.ValueListBuilder`1") {
                const auto& m = find_method_on(td_vlb, name, mr_sig);
                require(esz == 1 || esz == 2, "expected char/byte ValueListBuilder<T>");
                step.kind = Step::Kind::CallBody;
                step.index = compile_body(m, esz);
                step.target = &m;
                return step;
            }
            if (owner == "System.Span`1") {
                step.kind = Step::Kind::Service;
                step.arg_size = esz ? esz : parent_char;
                const auto* sig_data = core.image.bytes.data() + mr_sig.offset;
                const uint8_t pcount = mr_sig.size >= 2 ? sig_data[1] : 0;
                if (name == ".ctor") {
                    step.service = (mr_sig.size >= 4 && sig_data[3] == 0x0f) ? ServiceOp::Span_CtorPtr : ServiceOp::Span_CtorRef;
                    return step;
                }
                if (name == "get_Length") { step.service = ServiceOp::Span_GetLength; return step; }
                if (name == "get_Item") { step.service = ServiceOp::Span_GetItem; return step; }
                if (name == "Slice") { step.service = pcount == 1 ? ServiceOp::Span_Slice1 : ServiceOp::Span_Slice2; return step; }
                if (name == "CopyTo") { step.service = ServiceOp::Span_CopyTo; return step; }
                if (name == "TryCopyTo") { step.service = ServiceOp::Span_TryCopyTo; return step; }
                if (name == "op_Implicit") {
                    bool from_array = false;
                    for (size_t k = 0; k < mr_sig.size; ++k) if (sig_data[k] == 0x1du) from_array = true;
                    step.service = from_array ? ServiceOp::Span_OpImplicitArray : ServiceOp::Span_OpImplicitReadOnly;
                    return step;
                }
            }
            if (owner == "System.ReadOnlySpan`1") {
                step.kind = Step::Kind::Service;
                step.arg_size = esz ? esz : parent_char;
                const auto* sig_data = core.image.bytes.data() + mr_sig.offset;
                const uint8_t pcount = mr_sig.size >= 2 ? sig_data[1] : 0;
                if (name == ".ctor") {
                    if (pcount == 1) step.service = ServiceOp::RoSpan_CtorRef;
                    else step.service = (mr_sig.size >= 4 && sig_data[3] == 0x0f) ? ServiceOp::RoSpan_CtorPtr : ServiceOp::RoSpan_CtorRef;
                    return step;
                }
                if (name == "get_Length") { step.service = ServiceOp::RoSpan_GetLength; return step; }
                if (name == "get_IsEmpty") { step.service = ServiceOp::RoSpan_GetIsEmpty; return step; }
                if (name == "get_Item") { step.service = ServiceOp::RoSpan_GetItem; return step; }
                if (name == "Slice") { step.service = pcount == 1 ? ServiceOp::RoSpan_Slice1 : ServiceOp::RoSpan_Slice2; return step; }
                if (name == "CopyTo") { step.service = ServiceOp::RoSpan_CopyTo; return step; }
                if (name == "op_Implicit") { step.service = ServiceOp::RoSpan_OpImplicitArray; return step; }
            }
            if (owner == "System.Buffers.ArrayPool`1") {
                step.kind = Step::Kind::Service;
                step.arg_size = esz ? esz : parent_char;
                if (name == "get_Shared") { step.service = ServiceOp::ArrayPool_GetShared; return step; }
                if (name == "Rent") { step.service = ServiceOp::ArrayPool_Rent; return step; }
                if (name == "Return") { step.service = ServiceOp::ArrayPool_Return; return step; }
            }
            if (owner == "System.ValueTuple`2" && name == ".ctor") {
                step.kind = Step::Kind::Service;
                step.service = ServiceOp::Tuple2_Ctor;
                return step;
            }
            if (owner == "System.Nullable`1" && name == ".ctor" && esz == 2) {
                step.kind = Step::Kind::Service;
                step.service = ServiceOp::NullableChar_Ctor;
                return step;
            }
        }
        require(false, "unsupported CoreLib call in TimeSpan text graph");
        return step;
    }

    Step bind_resolved_method(const Method& m, std::string_view owner, std::string_view name,
                              uint8_t child_char, uint8_t parent_char) {
        Step step;
        step.target = &m;
        if (should_inline_body(owner, name)) {
            step.kind = Step::Kind::CallBody;
            const uint8_t target_char = child_char ? child_char :
                (owner == "System.Collections.Generic.ValueListBuilder`1" ? parent_char : 0);
            step.index = compile_body(m, target_char);
            return step;
        }
        step.kind = Step::Kind::Service;
        step.arg_size = child_char ? child_char : parent_char;

        if (owner == "System.String") {
            if (name == "get_Length") { step.service = ServiceOp::String_GetLength; return step; }
            if (name == "get_Chars") { step.service = ServiceOp::String_GetChars; return step; }
            if (name == "Concat") {
                step.service = m.parameter_count == 2 ? ServiceOp::String_Concat2 : ServiceOp::String_Concat3;
                return step;
            }
            if (name == ".ctor" && m.parameter_count == 1) {
                step.service = ServiceOp::String_CtorRoCharSpan;
                return step;
            }
        }
        if (owner == "System.MemoryExtensions") {
            if (name == "AsSpan") { step.service = ServiceOp::MemoryExtensions_AsSpan; return step; }
            if (name == "EqualsOrdinal") { step.service = ServiceOp::MemoryExtensions_EqualsOrdinal; return step; }
            if (name == "Trim") { step.service = ServiceOp::MemoryExtensions_Trim; return step; }
            if (name == "IndexOfAnyExceptInRange") { step.service = ServiceOp::MemoryExtensions_IndexOfAnyExceptInRange; return step; }
        }
        if (owner == "System.Runtime.InteropServices.MemoryMarshal") {
            const auto tree = reader.read(m.token);
            const auto& slots = tree.signature.children;
            const bool ro = slots.size() == 2 && slots[1].kind == E::GenericInst &&
                            !slots[1].children.empty() && slots[1].children[0].type_token == td_rospan;
            if (name == "GetReference") {
                step.service = ro ? ServiceOp::MemoryMarshal_GetReferenceRoSpan : ServiceOp::MemoryMarshal_GetReferenceSpan;
                return step;
            }
            if (name == "AsBytes") {
                step.service = ro ? ServiceOp::MemoryMarshal_AsBytesRoSpan : ServiceOp::MemoryMarshal_AsBytesSpan;
                return step;
            }
        }
        if (owner == "System.Runtime.CompilerServices.RuntimeHelpers") {
            if (name == "CreateSpan") { step.service = ServiceOp::RuntimeHelpers_CreateSpan; return step; }
            if (name == "IsReferenceOrContainsReferences") {
                step.service = ServiceOp::RuntimeHelpers_IsRefOrContainsRef;
                return step;
            }
        }
        if (owner == "System.Runtime.CompilerServices.Unsafe") {
            if (name == "Add") { step.service = ServiceOp::Unsafe_Add; return step; }
            if (name == "AreSame") { step.service = ServiceOp::Unsafe_AreSame; return step; }
            if (name == "BitCast") { step.service = ServiceOp::Unsafe_BitCast; return step; }
            if (name == "CopyBlockUnaligned") { step.service = ServiceOp::Unsafe_CopyBlockUnaligned; return step; }
        }
        if (owner == "System.Type") {
            if (name == "GetTypeFromHandle") { step.service = ServiceOp::Type_GetTypeFromHandle; return step; }
            if (name == "op_Equality") { step.service = ServiceOp::Type_OpEquality; return step; }
        }
        if (owner == "System.Globalization.DateTimeFormatInfo") {
            if (name == "GetInstance") { step.service = ServiceOp::Dtfi_GetInstance; return step; }
            if (name == "get_InvariantInfo") { step.service = ServiceOp::Dtfi_GetInvariantInfo; return step; }
            if (name == "get_DecimalSeparator") { step.service = ServiceOp::Dtfi_GetDecimalSeparator; return step; }
            if (name == "get_AbbreviatedMonthNames") { step.service = ServiceOp::Dtfi_GetAbbrevMonths; return step; }
            if (name == "get_AbbreviatedDayNames") { step.service = ServiceOp::Dtfi_GetAbbrevDays; return step; }
        }
        if (owner == "System.Globalization.CultureInfo") {
            if (name == "get_InvariantCulture") { step.service = ServiceOp::CultureInfo_GetInvariant; return step; }
            if (name == "get_DateTimeFormat") { step.service = ServiceOp::CultureInfo_GetDateTimeFormat; return step; }
        }
        if (owner == "System.Text.Encoding") {
            if (name == "get_UTF8") { step.service = ServiceOp::Encoding_GetUtf8; return step; }
            if (name == "GetByteCount") { step.service = ServiceOp::Encoding_GetByteCount; return step; }
            if (name == "GetBytes") {
                step.service = m.parameter_count == 1 ? ServiceOp::Encoding_GetBytesString : ServiceOp::Encoding_GetBytesSpan;
                return step;
            }
        }
        if (owner == "System.Text.Rune") {
            if (name == ".ctor") { step.service = ServiceOp::Rune_CtorChar; return step; }
            if (name == "get_Utf8SequenceLength") { step.service = ServiceOp::Rune_GetUtf8Len; return step; }
            if (name == "EncodeToUtf8") { step.service = ServiceOp::Rune_EncodeToUtf8; return step; }
        }
        if (owner == "System.Text.ValueStringBuilder") {
            if (name == ".ctor") {
                const auto tree = reader.read(m.token);
                const auto& slots = tree.signature.children;
                step.service = (slots.size() == 2 && slots[1].kind == E::I4)
                    ? ServiceOp::Vsb_CtorCapacity : ServiceOp::Vsb_CtorSpan;
                return step;
            }
            if (name == "Append") { step.service = ServiceOp::Vsb_AppendChar; return step; }
            if (name == "AsSpan") { step.service = ServiceOp::Vsb_AsSpan; return step; }
            if (name == "Dispose") { step.service = ServiceOp::Vsb_Dispose; return step; }
            if (name == "set_Length") { step.service = ServiceOp::Vsb_SetLength; return step; }
        }
        if (owner == "System.Int32" && name == "TryFormat") {
            const auto tree = reader.read(m.token);
            const auto& slots = tree.signature.children;
            require(slots.size() == 5 && slots[1].kind == E::GenericInst && slots[1].children.size() == 2,
                    "unexpected Int32::TryFormat signature");
            step.service = slots[1].children[1].kind == E::U1 ? ServiceOp::Int32_TryFormatBytes : ServiceOp::Int32_TryFormatChars;
            return step;
        }
        if (owner == "System.UInt32" && name == "Log2") {
            step.service = ServiceOp::UInt32_Log2;
            return step;
        }
        if (owner == "System.SR") {
            if (name == "Format") {
                require(m.parameter_count == 2, "unexpected SR.Format arity");
                step.service = ServiceOp::SR_Format1;
                return step;
            }
            step.service = ServiceOp::SR_GetResource;
            step.index = intern_resource(name);
            return step;
        }
        if (owner == "System.SystemException" && name == ".ctor") {
            step.service = ServiceOp::SystemException_Ctor;
            return step;
        }
        if (owner == "System.ArithmeticException" && name == ".ctor") {
            step.service = ServiceOp::ArithmeticException_Ctor;
            return step;
        }
        if (owner == "System.Exception" && name == "set_HResult") {
            step.service = ServiceOp::Exception_SetHResult;
            return step;
        }
        if (owner == "System.ThrowHelper" && name == "ThrowArgumentOutOfRangeException") {
            step.service = ServiceOp::Throw_ArgumentOutOfRange;
            return step;
        }
        require(false, "unsupported CoreLib service target in TimeSpan text graph");
        return step;
    }

    uint32_t compile_body(const Method& m, uint8_t char_size) {
        const auto key = std::make_pair(m.token, char_size);
        if (const auto it = body_map.find(key); it != body_map.end()) return it->second;
        require(!m.has_sections && m.il_size > 0 && !(m.impl_flags & ~0x0108u),
                "unexpected CoreLib IL body flags in TimeSpan text graph");
        require(bodies.size() < max_bodies, "TimeSpan text body limit exceeded");
        require(bytes + m.il_size <= max_graph_bytes, "TimeSpan text IL byte budget exceeded");

        const auto idx = static_cast<uint32_t>(bodies.size());
        body_map.emplace(key, idx);
        bodies.emplace_back();
        bytes += m.il_size;

        Body body;
        body.method = &m;
        body.char_size = char_size;
        body.instance = (m.calling_convention & 0x20u) != 0;
        body.arg_count = static_cast<uint8_t>(m.parameter_count + (body.instance ? 1u : 0u));
        const auto sig_tree = reader.read(m.token);
        body.returns_value = !sig_tree.signature.children.empty() &&
                             sig_tree.signature.children[0].kind != E::Void;

        body.fn.origin = &core.image;
        body.fn.method = &m;
        body.fn.owner = core.owners.at(m.token);
        typed::decode(core, body.fn);

        if (m.local_count) {
            require((m.local_signature >> 24) == 17, "invalid CoreLib local signature token");
            const auto lb = t.blob(t.get(17, m.local_signature & mask, 0));
            const auto loc_nodes = metadata::decode_local_signature_tree(
                core.image.bytes.data() + lb.offset, lb.size, lb.offset,
                {t.count(2), t.count(1), 2, 2});
            require(loc_nodes.size() == m.local_count, "mismatched CoreLib local count");
            body.locals.reserve(loc_nodes.size());
            for (const auto& ln : loc_nodes) body.locals.push_back(classify_local(ln));
        }

        bodies[idx] = std::move(body);

        std::vector<Step> steps(bodies[idx].fn.code.size());
        for (size_t i = 0; i < bodies[idx].fn.code.size(); ++i) {
            const auto ins = bodies[idx].fn.code[i];
            require(!ins.tail && !ins.read_only && !ins.is_volatile && !ins.alignment,
                    "unsupported prefix in TimeSpan text graph");
            Step step;
            switch (ins.op) {
            case 0x28: case 0x6f: case 0x73:
                step = bind_call_step(ins, char_size);
                break;
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: case 0x80:
                step.kind = Step::Kind::Field;
                step.field = classify_field(ins.operand, char_size);
                break;
            case 0x72: {
                step.kind = Step::Kind::StringLiteral;
                const auto text = us.read_with_control_flags(ins.operand, m.il_offset + ins.il, 4096);
                step.index = intern_literal(text);
                break;
            }
            case 0xd0: {
                step.kind = Step::Kind::TypeToken;
                step.type = classify_type_token(ins.operand, char_size);
                if (step.type == TypeKind::RvaPow10) {
                    const auto data = read_rva_field(pe, t, ins.operand, 32);
                    if (pow10_table.empty()) pow10_table = data;
                    else require(pow10_table == data, "inconsistent Pow10 table RVA");
                } else if (step.type == TypeKind::RvaCountDigits) {
                    const auto data = read_rva_field(pe, t, ins.operand, 256);
                    if (count_digits_table.empty()) count_digits_table = data;
                    else require(count_digits_table == data, "inconsistent CountDigits table RVA");
                }
                break;
            }
            case 0x71: case 0x81: case 0x8c: case 0x8d: case 0xfe15: case 0xfe1c:
                step.kind = Step::Kind::TypeToken;
                step.type = classify_type_token(ins.operand, char_size);
                break;
            default:
                switch (ins.op) {
                case 0x00:
                case 0x02: case 0x03: case 0x04: case 0x05:
                case 0x06: case 0x07: case 0x08: case 0x09:
                case 0x0a: case 0x0b: case 0x0c: case 0x0d:
                case 0x0e: case 0x0f: case 0x10: case 0x11: case 0x12: case 0x13:
                case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
                case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f:
                case 0x20: case 0x21: case 0x25: case 0x26: case 0x2a:
                case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: case 0x30:
                case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37:
                case 0x38: case 0x39: case 0x3a: case 0x3b: case 0x3c: case 0x3d:
                case 0x3e: case 0x3f: case 0x40: case 0x41: case 0x42: case 0x43: case 0x44:
                case 0x45:
                case 0x47: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x50:
                case 0x51: case 0x52: case 0x53: case 0x54: case 0x55:
                case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e:
                case 0x5f: case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: case 0x65: case 0x66:
                case 0x67: case 0x68: case 0x69: case 0x6a: case 0x6d: case 0x6e:
                case 0x7a: case 0x8e: case 0x9a: case 0xa2:
                case 0xd1: case 0xd2: case 0xd3: case 0xd6: case 0xd9: case 0xe0:
                case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: case 0xfe0f:
                    break;
                default:
                    require(false, "unsupported opcode in TimeSpan text graph");
                }
                break;
            }
            steps[i] = step;
        }
        bodies[idx].steps = std::move(steps);
        return idx;
    }

    uint32_t compile_cctor(uint32_t td) {
        const auto row = td & mask;
        const auto start = t.get(2, row, 5);
        const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
        for (uint32_t i = start; i < end; ++i) {
            const auto& m = core.image.methods.at(i - 1);
            if (m.name == ".cctor") return compile_body(m, 0);
        }
        require(false, "missing required .cctor in CoreLib");
        return UINT32_MAX;
    }
};

EntryKind classify_entry(std::string_view name, const typed::Call& call) {
    const auto& p = call.signature.parameters;
    if (name == "ToString") {
        if (p.empty()) return EntryKind::ToString0;
        if (p.size() == 1) return EntryKind::ToString1;
        return EntryKind::ToString2;
    }
    if (name == "TryFormat") {
        return p[0] == typed::Type{typed::Kind::ByteSpan} ? EntryKind::TryFormatBytes : EntryKind::TryFormatChars;
    }
    const bool span = p[0] == typed::Type{typed::Kind::ReadOnlyCharSpan};
    if (name == "Parse") {
        if (span) return EntryKind::ParseSpan2;
        return p.size() == 1 ? EntryKind::ParseStr1 : EntryKind::ParseStr2;
    }
    if (name == "TryParse") {
        if (span) return p.size() == 2 ? EntryKind::TryParseSpan2 : EntryKind::TryParseSpan3;
        return p.size() == 2 ? EntryKind::TryParseStr2 : EntryKind::TryParseStr3;
    }
    const bool multi = p.size() >= 2 && p[1] == typed::Type{typed::Kind::StringArray};
    if (name == "ParseExact") {
        if (multi) {
            if (span) return EntryKind::ParseExactMultiSpan4;
            return p.size() == 3 ? EntryKind::ParseExactMultiStr3 : EntryKind::ParseExactMultiStr4;
        }
        if (span) return EntryKind::ParseExactSpan4;
        return p.size() == 3 ? EntryKind::ParseExactStr3 : EntryKind::ParseExactStr4;
    }
    if (name == "TryParseExact") {
        if (multi) {
            if (span) return p.size() == 4 ? EntryKind::TryParseExactMultiSpan4 : EntryKind::TryParseExactMultiSpan5;
            return p.size() == 4 ? EntryKind::TryParseExactMultiStr4 : EntryKind::TryParseExactMultiStr5;
        }
        if (span) return p.size() == 4 ? EntryKind::TryParseExactSpan4 : EntryKind::TryParseExactSpan5;
        return p.size() == 4 ? EntryKind::TryParseExactStr4 : EntryKind::TryParseExactStr5;
    }
    require(false, "unsupported TimeSpan text entry name");
    return EntryKind::ToString0;
}

bool match_entry_method(const Method& m, EntryKind ek, metadata::MethodSignatureReader& reader,
                        uint32_t td_ts, uint32_t td_span, uint32_t td_rospan, uint32_t td_ifp, uint32_t td_styles) {
    const auto is_span = [&](const Node& n, E elem) {
        return n.kind == E::GenericInst && n.children.size() == 2 &&
               n.children[0].type_token == td_span && n.children[1].kind == elem;
    };
    const auto is_rochar = [&](const Node& n) {
        return n.kind == E::GenericInst && n.children.size() == 2 &&
               n.children[0].type_token == td_rospan && n.children[1].kind == E::Char;
    };
    const auto is_ts = [&](const Node& n) { return n.kind == E::ValueType && n.type_token == td_ts; };
    const auto is_out_ts = [&](const Node& n) {
        return n.kind == E::ByRef && n.children.size() == 1 && is_ts(n.children[0]);
    };
    const auto is_ifp = [&](const Node& n) { return n.kind == E::Class && n.type_token == td_ifp; };
    const auto is_styles = [&](const Node& n) { return n.kind == E::ValueType && n.type_token == td_styles; };
    const auto is_str_arr = [&](const Node& n) {
        return n.kind == E::SzArray && n.children.size() == 1 && n.children[0].kind == E::String;
    };

    const bool inst = (m.calling_convention & 0x20u) != 0;
    const auto sig = reader.read(m.token);
    const auto& s = sig.signature.children;
    switch (ek) {
    case EntryKind::ToString0:
        return inst && m.name == "ToString" && s.size() == 1 && s[0].kind == E::String;
    case EntryKind::ToString1:
        return inst && m.name == "ToString" && s.size() == 2 && s[0].kind == E::String && s[1].kind == E::String;
    case EntryKind::ToString2:
        return inst && m.name == "ToString" && s.size() == 3 && s[0].kind == E::String && s[1].kind == E::String && is_ifp(s[2]);
    case EntryKind::TryFormatChars:
    case EntryKind::TryFormatBytes:
        return inst && m.name == "TryFormat" && s.size() == 5 && s[0].kind == E::Boolean &&
               is_span(s[1], ek == EntryKind::TryFormatBytes ? E::U1 : E::Char) &&
               s[2].kind == E::ByRef && s[2].children.size() == 1 && s[2].children[0].kind == E::I4 &&
               is_rochar(s[3]) && is_ifp(s[4]);
    case EntryKind::ParseStr1:
        return !inst && m.name == "Parse" && s.size() == 2 && is_ts(s[0]) && s[1].kind == E::String;
    case EntryKind::ParseStr2:
        return !inst && m.name == "Parse" && s.size() == 3 && is_ts(s[0]) && s[1].kind == E::String && is_ifp(s[2]);
    case EntryKind::ParseSpan2:
        return !inst && m.name == "Parse" && s.size() == 3 && is_ts(s[0]) && is_rochar(s[1]) && is_ifp(s[2]);
    case EntryKind::TryParseStr2:
        return !inst && m.name == "TryParse" && s.size() == 3 && s[0].kind == E::Boolean && s[1].kind == E::String && is_out_ts(s[2]);
    case EntryKind::TryParseStr3:
        return !inst && m.name == "TryParse" && s.size() == 4 && s[0].kind == E::Boolean && s[1].kind == E::String && is_ifp(s[2]) && is_out_ts(s[3]);
    case EntryKind::TryParseSpan2:
        return !inst && m.name == "TryParse" && s.size() == 3 && s[0].kind == E::Boolean && is_rochar(s[1]) && is_out_ts(s[2]);
    case EntryKind::TryParseSpan3:
        return !inst && m.name == "TryParse" && s.size() == 4 && s[0].kind == E::Boolean && is_rochar(s[1]) && is_ifp(s[2]) && is_out_ts(s[3]);
    case EntryKind::ParseExactStr3:
        return !inst && m.name == "ParseExact" && s.size() == 4 && is_ts(s[0]) && s[1].kind == E::String && s[2].kind == E::String && is_ifp(s[3]);
    case EntryKind::ParseExactStr4:
        return !inst && m.name == "ParseExact" && s.size() == 5 && is_ts(s[0]) && s[1].kind == E::String && s[2].kind == E::String && is_ifp(s[3]) && is_styles(s[4]);
    case EntryKind::ParseExactSpan4:
        return !inst && m.name == "ParseExact" && s.size() == 5 && is_ts(s[0]) && is_rochar(s[1]) && is_rochar(s[2]) && is_ifp(s[3]) && is_styles(s[4]);
    case EntryKind::ParseExactMultiStr3:
        return !inst && m.name == "ParseExact" && s.size() == 4 && is_ts(s[0]) && s[1].kind == E::String && is_str_arr(s[2]) && is_ifp(s[3]);
    case EntryKind::ParseExactMultiStr4:
        return !inst && m.name == "ParseExact" && s.size() == 5 && is_ts(s[0]) && s[1].kind == E::String && is_str_arr(s[2]) && is_ifp(s[3]) && is_styles(s[4]);
    case EntryKind::ParseExactMultiSpan4:
        return !inst && m.name == "ParseExact" && s.size() == 5 && is_ts(s[0]) && is_rochar(s[1]) && is_str_arr(s[2]) && is_ifp(s[3]) && is_styles(s[4]);
    case EntryKind::TryParseExactStr4:
        return !inst && m.name == "TryParseExact" && s.size() == 5 && s[0].kind == E::Boolean && s[1].kind == E::String && s[2].kind == E::String && is_ifp(s[3]) && is_out_ts(s[4]);
    case EntryKind::TryParseExactStr5:
        return !inst && m.name == "TryParseExact" && s.size() == 6 && s[0].kind == E::Boolean && s[1].kind == E::String && s[2].kind == E::String && is_ifp(s[3]) && is_styles(s[4]) && is_out_ts(s[5]);
    case EntryKind::TryParseExactSpan4:
        return !inst && m.name == "TryParseExact" && s.size() == 5 && s[0].kind == E::Boolean && is_rochar(s[1]) && is_rochar(s[2]) && is_ifp(s[3]) && is_out_ts(s[4]);
    case EntryKind::TryParseExactSpan5:
        return !inst && m.name == "TryParseExact" && s.size() == 6 && s[0].kind == E::Boolean && is_rochar(s[1]) && is_rochar(s[2]) && is_ifp(s[3]) && is_styles(s[4]) && is_out_ts(s[5]);
    case EntryKind::TryParseExactMultiStr4:
        return !inst && m.name == "TryParseExact" && s.size() == 5 && s[0].kind == E::Boolean && s[1].kind == E::String && is_str_arr(s[2]) && is_ifp(s[3]) && is_out_ts(s[4]);
    case EntryKind::TryParseExactMultiStr5:
        return !inst && m.name == "TryParseExact" && s.size() == 6 && s[0].kind == E::Boolean && s[1].kind == E::String && is_str_arr(s[2]) && is_ifp(s[3]) && is_styles(s[4]) && is_out_ts(s[5]);
    case EntryKind::TryParseExactMultiSpan4:
        return !inst && m.name == "TryParseExact" && s.size() == 5 && s[0].kind == E::Boolean && is_rochar(s[1]) && is_str_arr(s[2]) && is_ifp(s[3]) && is_out_ts(s[4]);
    case EntryKind::TryParseExactMultiSpan5:
        return !inst && m.name == "TryParseExact" && s.size() == 6 && s[0].kind == E::Boolean && is_rochar(s[1]) && is_str_arr(s[2]) && is_ifp(s[3]) && is_styles(s[4]) && is_out_ts(s[5]);
    }
    return false;
}

}  // namespace timespan_text
}  // namespace

size_t ManagedCalls::bind_timespan_text(const typed::Module& source, uint32_t token,
                                        const typed::Call& call, uint32_t constraint) {
    using namespace timespan_text;
    if (!typed::LinkedTimeSpanText::candidate(call)) return 0;
    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* img) {
            return img->assembly_name == name;
        });
    };
    const bool has_core = loaded("System.Private.CoreLib");
    const bool has_runtime = loaded("System.Runtime");
    if (!has_core && !has_runtime) return 0; // bare-load compatibility
    require(has_core, "missing System.Private.CoreLib for TimeSpan text");

    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto key = std::make_tuple(&source.image, token, constraint);
    if (index_->timespan_texts.count(key)) return 0;

    metadata::MemberIdentity ref;
    require(metadata::read_member_identity(source.pe, source.tables, token, ref) == 0,
            "invalid TimeSpan text MemberRef");
    require(ref.assembly == runtime_identity || ref.assembly == core_identity,
            "unexpected TimeSpan text assembly identity");

    const auto& from = *index_->by_image.at(&source.image);
    std::string target_type = ref.type;
    if (constraint) {
        require(ref.type == "System.Object" && ref.name == "ToString" && call.signature.parameters.empty(),
                "unsupported constrained TimeSpan text call");
        uint32_t owner_td = 0;
        const auto* core_view = index_->runtime_definition(from.view(), constraint, owner_td);
        require(core_view != nullptr && owner_td != 0, "invalid constrained TimeSpan type");
        target_type = "System.TimeSpan";
    } else {
        require(ref.type == "System.TimeSpan", "unexpected TimeSpan text declaring type");
    }

    const auto resolved = index_->catalog.resolve(ref.assembly, target_type);
    const auto& core_mod = *index_->modules.at(resolved.module);
    require(core_mod.identity == core_identity && !core_mod.module_init && &core_mod.image != &source.image,
            "invalid CoreLib module identity for TimeSpan text");

    const uint32_t td_token = 0x02000000u | resolved.type_rid;
    const auto td_span = find_typedef(core_mod.tables, "System", "Span`1");
    const auto td_rospan = find_typedef(core_mod.tables, "System", "ReadOnlySpan`1");
    const auto td_ifp = find_typedef(core_mod.tables, "System", "IFormatProvider");
    const auto td_styles = find_typedef(core_mod.tables, "System.Globalization", "TimeSpanStyles");

    const EntryKind ek = classify_entry(ref.name, call);
    const auto td_row = td_token & mask;
    const auto mstart = core_mod.tables.get(2, td_row, 5);
    const auto mend = td_row == core_mod.tables.count(2) ? core_mod.tables.count(6) + 1 : core_mod.tables.get(2, td_row + 1, 5);
    metadata::MethodSignatureReader core_reader(core_mod.pe, core_mod.tables);

    const Method* entry_method = nullptr;
    for (uint32_t i = mstart; i < mend; ++i) {
        const auto& m = core_mod.image.methods.at(i - 1);
        if (!match_entry_method(m, ek, core_reader, td_token, td_span, td_rospan, td_ifp, td_styles)) continue;
        require(entry_method == nullptr, "ambiguous TimeSpan text MethodDef in CoreLib");
        entry_method = &m;
    }
    require(entry_method != nullptr && core_mod.view().owners.at(entry_method->token) == td_token,
            "missing TimeSpan text MethodDef in CoreLib");
    require((entry_method->flags & 7u) == 6u, "TimeSpan text target must be public");

    auto graph = std::make_unique<typed::LinkedTimeSpanText>();
    graph->kind_ = ek;
    graph->image_ = &core_mod.image;
    Binder binder(core_mod.view(), *graph, graph->bodies_, graph->literals_,
                  graph->two_digits_bytes_, graph->pow10_table_, graph->count_digits_table_, graph->bytes_);
    graph->entry_index_ = binder.compile_body(*entry_method, 0);
    graph->tsf_cctor_index_ = binder.compile_cctor(binder.td_ts_format);
    graph->dtf_cctor_index_ = binder.compile_cctor(binder.td_dt_format);
    const auto graph_bytes = graph->bytes_;
    index_->timespan_texts.emplace(key, std::move(graph));
    return graph_bytes;
}

const typed::LinkedTimeSpanText* ManagedCalls::timespan_text(const Image& source, uint32_t token,
                                                             uint32_t constraint) const {
    if (!index_) return nullptr;
    const auto it = index_->timespan_texts.find(std::make_tuple(&source, token, constraint));
    return it == index_->timespan_texts.end() ? nullptr : it->second.get();
}

const typed::LinkedTimeSpanText* ManagedCalls::bind_boxed_timespan_text(const typed::Module& source,
                                                                        uint32_t token, uint8_t slot) {
    using namespace timespan_text;
    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* img) {
            return img->assembly_name == name;
        });
    };
    const bool has_core = loaded("System.Private.CoreLib");
    const bool has_runtime = loaded("System.Runtime");
    if (!has_core && !has_runtime) return nullptr;
    require(has_core, "missing System.Private.CoreLib for boxed TimeSpan formatting");
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto key = std::make_pair(&source.image, token);
    if (const auto it = index_->boxed_timespan_texts.find(key); it != index_->boxed_timespan_texts.end()) {
        return it->second.get();
    }
    metadata::MemberIdentity ref;
    require(metadata::read_member_identity(source.pe, source.tables, token, ref) == 0,
            "invalid boxed TimeSpan formatting MemberRef");
    require(ref.assembly == runtime_identity || ref.assembly == core_identity,
            "unexpected boxed TimeSpan formatting assembly identity");
    const auto resolved = index_->catalog.resolve(ref.assembly, "System.TimeSpan");
    const auto& core_mod = *index_->modules.at(resolved.module);
    require(core_mod.identity == core_identity && !core_mod.module_init && &core_mod.image != &source.image,
            "invalid System.Private.CoreLib for boxed TimeSpan formatting");
    const uint32_t td_ts = 0x02000000u | resolved.type_rid;
    const auto td_span = find_typedef(core_mod.tables, "System", "Span`1");
    const auto td_rospan = find_typedef(core_mod.tables, "System", "ReadOnlySpan`1");
    const auto td_ifp = find_typedef(core_mod.tables, "System", "IFormatProvider");
    const auto td_styles = find_typedef(core_mod.tables, "System.Globalization", "TimeSpanStyles");

    const EntryKind ek = slot == 0 ? EntryKind::ToString0 :
                         slot == 1 ? EntryKind::ToString2 :
                         slot == 2 ? EntryKind::TryFormatChars : EntryKind::TryFormatBytes;
    const auto td_row = td_ts & mask;
    const auto mstart = core_mod.tables.get(2, td_row, 5);
    const auto mend = td_row == core_mod.tables.count(2) ? core_mod.tables.count(6) + 1 : core_mod.tables.get(2, td_row + 1, 5);
    metadata::MethodSignatureReader core_reader(core_mod.pe, core_mod.tables);

    const Method* entry_method = nullptr;
    for (uint32_t i = mstart; i < mend; ++i) {
        const auto& m = core_mod.image.methods.at(i - 1);
        if (!match_entry_method(m, ek, core_reader, td_ts, td_span, td_rospan, td_ifp, td_styles)) continue;
        require(entry_method == nullptr, "ambiguous boxed TimeSpan formatting MethodDef in CoreLib");
        entry_method = &m;
    }
    require(entry_method != nullptr && core_mod.view().owners.at(entry_method->token) == td_ts,
            "missing boxed TimeSpan formatting implementation in CoreLib");
    require((entry_method->flags & 7u) == 6u, "boxed TimeSpan formatting target must be public");

    auto graph = std::make_unique<typed::LinkedTimeSpanText>();
    graph->kind_ = ek;
    graph->image_ = &core_mod.image;
    Binder binder(core_mod.view(), *graph, graph->bodies_, graph->literals_,
                  graph->two_digits_bytes_, graph->pow10_table_, graph->count_digits_table_, graph->bytes_);
    graph->entry_index_ = binder.compile_body(*entry_method, 0);
    graph->tsf_cctor_index_ = binder.compile_cctor(binder.td_ts_format);
    graph->dtf_cctor_index_ = binder.compile_cctor(binder.td_dt_format);
    const auto* ptr = graph.get();
    index_->boxed_timespan_texts.emplace(key, std::move(graph));
    return ptr;
}

const typed::LinkedTimeSpanText* ManagedCalls::boxed_timespan_text(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto it = index_->boxed_timespan_texts.find(std::make_pair(&source, token));
    return it == index_->boxed_timespan_texts.end() ? nullptr : it->second.get();
}
