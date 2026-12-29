// Included in novaclr::vm by managed_calls.cpp.
// Binds and verifies the original .NET 10.0.14 System.Private.CoreLib.dll IL
// call graph for System.TimeOnly formatting (ToString, ToShortTimeString,
// ToLongTimeString, TryFormat<char>, TryFormat<byte>, and boxed interfaces).
namespace typed {

bool LinkedTimeFormat::candidate(const Call& call) noexcept {
    if (call.builtin != Builtin::DateValue || call.owner != Type{Kind::TimeOnly} || !call.signature.instance)
        return false;
    const auto& p = call.signature.parameters;
    if (call.signature.result == Type{Kind::String}) {
        if (p.empty()) return true;
        if (p.size() == 1 && (p[0] == Type{Kind::String} || p[0] == Type{Kind::InvariantCulture})) return true;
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

}  // namespace typed

namespace {
namespace time_format {

using Graph = typed::LinkedTimeFormat;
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
constexpr size_t max_bodies = 96;
constexpr size_t max_graph_bytes = 32768;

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

    uint32_t td_time_only = 0;
    uint32_t td_date_time = 0;
    uint32_t td_time_span = 0;
    uint32_t td_dt_format = 0;
    uint32_t td_vlb = 0;
    uint32_t td_span = 0;
    uint32_t td_rospan = 0;
    uint32_t td_string = 0;
    uint32_t td_char = 0;
    uint32_t td_byte = 0;
    uint32_t td_dtfi = 0;
    uint32_t td_culture = 0;
    uint32_t td_value_tuple2 = 0;
    uint32_t td_time_only_c = 0;
    uint32_t td_span_action = 0;

    std::map<std::pair<uint32_t, uint8_t>, uint32_t> body_map;
    std::map<std::u16string, uint32_t> literal_map;
    std::map<std::string, uint32_t> resource_map;
    std::vector<Body>& bodies;
    std::vector<std::u16string>& literals;
    std::vector<uint8_t>& two_digits_bytes;
    std::vector<uint8_t>& pow10_table;
    size_t& bytes;

    Binder(const typed::Module& c, Graph& g,
           std::vector<Body>& b, std::vector<std::u16string>& l,
           std::vector<uint8_t>& d2, std::vector<uint8_t>& p10, size_t& by)
        : core(c), pe(c.pe), t(c.tables), us(c.pe), reader(c.pe, c.tables), graph(g),
          bodies(b), literals(l), two_digits_bytes(d2), pow10_table(p10), bytes(by) {
        td_time_only = find_typedef(t, "System", "TimeOnly");
        td_date_time = find_typedef(t, "System", "DateTime");
        td_time_span = find_typedef(t, "System", "TimeSpan");
        td_dt_format = find_typedef(t, "System", "DateTimeFormat");
        td_vlb = find_typedef(t, "System.Collections.Generic", "ValueListBuilder`1");
        td_span = find_typedef(t, "System", "Span`1");
        td_rospan = find_typedef(t, "System", "ReadOnlySpan`1");
        td_string = find_typedef(t, "System", "String");
        td_char = find_typedef(t, "System", "Char");
        td_byte = find_typedef(t, "System", "Byte");
        td_dtfi = find_typedef(t, "System.Globalization", "DateTimeFormatInfo");
        td_culture = find_typedef(t, "System.Globalization", "CultureInfo");
        td_value_tuple2 = find_typedef(t, "System", "ValueTuple`2");
        td_span_action = find_typedef(t, "System.Buffers", "SpanAction`2");

        // Locate nested System.TimeOnly+<>c display class if present.
        for (uint32_t i = 1; i <= t.count(41); ++i) {
            if (t.get(41, i, 1) == (td_time_only & mask)) {
                const auto nested = t.get(41, i, 0);
                if (t.string(t.get(2, nested, 1)) == "<>c") {
                    td_time_only_c = 0x02000000u | nested;
                    break;
                }
            }
        }
        verify_layouts();
    }

    void verify_single_field_struct(uint32_t td, uint32_t expected_attrs,
                                    std::string_view fname, uint32_t expected_fflags, uint8_t tag) const {
        const auto row = td & mask;
        require(t.get(2, row, 0) == expected_attrs, "unexpected CoreLib value type attributes");
        const auto start = t.get(2, row, 4);
        const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
        uint32_t found = 0;
        for (uint32_t i = start; i < end; ++i) {
            const auto fflags = t.get(4, i, 0);
            if (fflags & 0x10u) continue;
            require(!found && fflags == expected_fflags && t.string(t.get(4, i, 1)) == fname,
                    "unexpected CoreLib struct instance field");
            const auto b = t.blob(t.get(4, i, 2));
            const auto* p = core.image.bytes.data() + b.offset;
            require(b.size == 2 && p[0] == 6 && p[1] == tag, "unexpected CoreLib struct field signature");
            found = 0x04000000u | i;
        }
        require(found != 0, "missing CoreLib struct instance field");
        for (uint32_t i = 1; i <= t.count(15); ++i) {
            if (t.get(15, i, 2) == row && (t.get(15, i, 0) || (t.get(15, i, 1) && t.get(15, i, 1) != 8)))
                require(false, "unexpected CoreLib struct class layout");
        }
        for (uint32_t i = 1; i <= t.count(16); ++i)
            require(t.get(16, i, 1) != (found & mask), "unexpected CoreLib struct field offset");
    }

    void verify_layouts() const {
        verify_single_field_struct(td_time_only, 0x100109u, "_ticks", 0x21u, 11);
        verify_single_field_struct(td_date_time, 0x102101u, "_dateData", 0x23u, 11);
        verify_single_field_struct(td_time_span, 0x102109u, "_ticks", 0x23u, 10);

        // Verify ValueListBuilder<T> has exactly _span, _arrayFromPool, _pos.
        const auto row = td_vlb & mask;
        const auto start = t.get(2, row, 4);
        const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
        bool has_span = false, has_arr = false, has_pos = false;
        for (uint32_t i = start; i < end; ++i) {
            if (t.get(4, i, 0) & 0x10u) continue;
            const auto nm = t.string(t.get(4, i, 1));
            if (nm == "_span") has_span = true;
            else if (nm == "_arrayFromPool") has_arr = true;
            else if (nm == "_pos") has_pos = true;
            else require(false, "unexpected ValueListBuilder<T> instance field");
        }
        require(has_span && has_arr && has_pos, "missing ValueListBuilder<T> field");
    }

    uint32_t intern_literal(const std::u16string& text) {
        const auto it = literal_map.find(text);
        if (it != literal_map.end()) return it->second;
        const auto idx = static_cast<uint32_t>(literals.size());
        literals.push_back(text);
        literal_map.emplace(text, idx);
        return idx;
    }

    uint32_t intern_resource(const std::string& sr_getter) {
        require(sr_getter.size() > 4 && sr_getter.substr(0, 4) == "get_", "expected SR resource getter");
        const auto key_ascii = sr_getter.substr(4);
        const auto it = resource_map.find(key_ascii);
        if (it != resource_map.end()) return it->second;
        const std::u16string key(key_ascii.begin(), key_ascii.end());
        const auto value = typed::linked_resource(core, key);
        const auto idx = intern_literal(value);
        resource_map.emplace(key_ascii, idx);
        return idx;
    }

    uint8_t resolve_char_arg(const Node& arg, uint8_t parent_char) const {
        if (arg.kind == E::Char) return 2;
        if (arg.kind == E::U1) return 1;
        if (arg.kind == E::MethodVar && arg.variable == 0 && parent_char) return parent_char;
        if (arg.kind == E::Var && arg.variable == 0 && parent_char) return parent_char;
        return 0;
    }

    // Resolve a MemberRef whose parent is a TypeSpec (generic instantiation in CoreLib).
    void inspect_member_ref(uint32_t mr_token, std::string& owner_name, std::string& member_name,
                            uint8_t parent_char, uint8_t& elem_size) const {
        const auto rid = mr_token & mask;
        require((mr_token >> 24) == 10 && rid && rid <= t.count(10), "invalid CoreLib MemberRef");
        const auto parent = t.get(10, rid, 0);
        member_name = std::string(t.string(t.get(10, rid, 1)));
        elem_size = 0;
        const auto pt = parent & 7u;
        const auto prid = parent >> 3;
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
            if (!elem_size && spec.children[1].kind == E::I4) elem_size = 4;
            if (!elem_size && spec.children[1].kind == E::U4) elem_size = 4;
        }
    }

    const Method& find_method_on(uint32_t td_token, std::string_view name,
                                 const metadata::ByteReader& sig_reader,
                                 metadata::FileRange mr_sig) const {
        const auto row = td_token & mask;
        const auto start = t.get(2, row, 5);
        const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
        const uint8_t* want = core.image.bytes.data() + mr_sig.offset;
        (void)sig_reader;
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
            if (token == td_time_only) return TypeKind::TimeOnly;
            if (token == td_date_time) return TypeKind::DateTime;
            if (token == td_time_span) return TypeKind::TimeSpan;
            if (token == td_string) return TypeKind::String;
            if (token == td_dtfi) return TypeKind::DateTimeFormatInfo;
            if (token == td_culture) return TypeKind::CultureInfo;
            require(false, "unsupported CoreLib TypeDef operand");
        }
        if (tbl == 4) {
            // ldtoken on RVA static field (e.g. Pow10UpToMaxFractionDigits)
            const auto name = t.string(t.get(4, rid, 1));
            require(!name.empty(), "invalid ldtoken field");
            return TypeKind::RvaPow10;
        }
        if (tbl == 27) {
            const auto spec = metadata::read_type_spec(pe, t, token, {2, 2}).type;
            if ((spec.kind == E::MethodVar || spec.kind == E::Var) && spec.variable == 0) {
                require(char_size == 1 || char_size == 2, "unresolved TChar TypeSpec");
                return TypeKind::TChar;
            }
            if (spec.kind == E::GenericInst && spec.children.size() == 2) {
                const auto hd = spec.children[0].type_token;
                const auto arg = spec.children[1];
                if (hd == td_span) return TypeKind::SpanTChar;
                if (hd == td_rospan) {
                    if (arg.kind == E::Char) return TypeKind::ReadOnlySpanChar;
                    return TypeKind::ReadOnlySpanTChar;
                }
                if (hd == td_vlb) return TypeKind::ValueListBuilderTChar;
            }
        }
        require(false, "unsupported CoreLib TypeSpec operand");
        return TypeKind::None;
    }

    LocalKind classify_local(const Node& node) const {
        if (node.kind == E::ValueType) {
            if (node.type_token == td_time_only) return LocalKind::TimeOnly;
            if (node.type_token == td_date_time) return LocalKind::DateTime;
            if (node.type_token == td_time_span) return LocalKind::TimeSpan;
        }
        if (node.kind == E::GenericInst && !node.children.empty()) {
            const auto hd = node.children[0].type_token;
            if (hd == td_vlb) return LocalKind::ValueListBuilder;
            if (hd == td_span) return LocalKind::Span;
            if (hd == td_rospan) return LocalKind::ReadOnlySpan;
            if (hd == td_value_tuple2) return LocalKind::Tuple2;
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
        if (owner == "System.TimeOnly" && name == "_ticks") return FieldId::TimeOnly_Ticks;
        if (owner == "System.DateTime" && name == "_dateData") return FieldId::DateTime_DateData;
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
        if (owner == "System.TimeOnly+<>c") {
            if (name == "<>9") return FieldId::TimeOnly_C9;
            if (name == "<>9__90_0") return FieldId::TimeOnly_C90_0;
            if (name == "<>9__90_1") return FieldId::TimeOnly_C90_1;
        }
        if (owner == "System.Globalization.DateTimeFormatInfo") {
            if (name == "amDesignatorUtf8") return FieldId::Dtfi_AmUtf8;
            if (name == "pmDesignatorUtf8") return FieldId::Dtfi_PmUtf8;
            if (name == "timeSeparatorUtf8") return FieldId::Dtfi_SepUtf8;
        }
        if (owner == "<PrivateImplementationDetails>" && tbl == 4) {
            const auto data = read_rva_field(pe, t, token, 200);
            if (two_digits_bytes.empty()) two_digits_bytes = data;
            else require(two_digits_bytes == data, "inconsistent TwoDigitsBytes RVA");
            return FieldId::Rva_TwoDigitsBytes;
        }
        require(false, "unsupported CoreLib field in TimeOnly formatting graph");
        return FieldId::None;
    }

    static bool is_unsupported_dt_branch(std::string_view owner, std::string_view name) {
        if (owner == "System.DateTimeFormat") {
            return name == "TryFormatO" || name == "TryFormatR" || name == "TryFormatS" ||
                   name == "TryFormatu" || name == "TryFormatInvariantG" || name == "PrepareFormatU" ||
                   name == "FormatDayOfWeek" || name == "FormatMonth" || name == "FormatHebrewMonthName" ||
                   name == "IsUseGenitiveForm" || name == "FormatCustomizedTimeZone";
        }
        if (owner == "System.Globalization.DateTimeFormatInfo") {
            return name == "get_ShortDatePattern" || name == "get_LongDatePattern" ||
                   name == "get_FullDateTimePattern" || name == "get_GeneralShortTimePattern" ||
                   name == "get_GeneralLongTimePattern" || name == "get_DateTimeOffsetPattern" ||
                   name == "get_MonthDayPattern" || name == "get_RFC1123Pattern" ||
                   name == "get_SortableDateTimePattern" || name == "get_UniversalSortableDateTimePattern" ||
                   name == "get_YearMonthPattern" || name == "get_FormatFlags" ||
                   name == "InternalGetMonthName" || name == "get_HasForceTwoDigitYears" ||
                   name == "DateSeparatorTChar";
        }
        if (owner == "System.Globalization.Calendar") {
            return name == "GetDayOfMonth" || name == "GetDayOfWeek" || name == "GetMonth" || name == "GetYear";
        }
        if (owner == "System.Globalization.HebrewNumber" && name == "Append") return true;
        if (owner == "System.LocalAppContextSwitches" && name == "get_FormatJapaneseFirstYearAsANumber") return true;
        if (owner == "System.TimeZoneInfo" && name == "GetLocalUtcOffset") return true;
        if (owner == "System.TimeSpan" && (name == "Negate" || name == "get_Hours" || name == "get_Minutes")) return true;
        if (owner == "System.Int32" && name == "ToString") return true;
        return false;
    }

    bool should_inline_body(std::string_view owner, std::string_view name) const {
        if (owner == "System.TimeOnly") {
            return name == "ToLongTimeString" || name == "ToShortTimeString" || name == "ToString" ||
                   name == "TryFormat" || name == "TryFormatCore" || name == "ToDateTime";
        }
        if (owner == "System.TimeOnly+<>c") {
            return name == "<ToString>b__90_0" || name == "<ToString>b__90_1";
        }
        if (owner == "System.DateTime") {
            return name == ".ctor" || name == "CreateUnchecked" || name == "get_UTicks" || name == "get_Ticks" ||
                   name == "get_Kind" || name == "get_Hour" || name == "get_Minute" || name == "get_Second" ||
                   name == "GetTime" || name == "GetTimePrecise";
        }
        if (owner == "System.TimeSpan") {
            return name == ".ctor" || name == "get_Ticks";
        }
        if (owner == "System.Math") {
            return name == "Min" || name == "Max" || name == "DivRem";
        }
        if (owner == "System.DateTimeFormat") {
            return name == "TryFormatTimeOnlyO" || name == "TryFormatTimeOnlyR" ||
                   name == "IsValidCustomTimeOnlyFormat" || name == "Format" || name == "TryFormat" ||
                   name == "ExpandStandardFormatToCustomPattern" || name == "FormatCustomized" ||
                   name == "FormatDigits" || name == "FormatFraction" || name == "AppendChar" ||
                   name == "AppendString" || name == "ParseRepeatPattern" || name == "ParseQuoteString" ||
                   name == "ParseNextChar" || name == "FormatCustomizedRoundripTimeZone" ||
                   name == "IsTimeOnlySpecialCase" || name == ".cctor";
        }
        if (owner == "System.Globalization.TimeSpanParse" && name == "Pow10UpToMaxFractionDigits") return true;
        if (owner == "System.Number") {
            return name == "WriteTwoDigits" || name == "WriteFourDigits" || name == "WriteDigits" ||
                   name == "UInt32ToDecChars" || name == "GetTwoDigitsBytesRef" ||
                   name == "get_TwoDigitsCharsAsBytes" || name == "get_TwoDigitsBytes";
        }
        if (owner == "System.Collections.Generic.ValueListBuilder`1") return true;
        if (owner == "System.String" && (name == "Create" || name == "IsNullOrEmpty")) return true;
        if (owner == "System.Char" && name == "IsAscii") return true;
        if (owner == "System.ThrowHelper" && name == "ThrowFormatException_BadFormatSpecifier") return true;
        if (owner == "System.FormatException" && name == ".ctor") return true;
        if (owner == "System.Globalization.DateTimeFormatInfo" &&
            (name == "AMDesignatorTChar" || name == "PMDesignatorTChar" || name == "TimeSeparatorTChar"))
            return true;
        return false;
    }

    Step bind_call_step(const typed::Instruction& ins, uint8_t parent_char) {
        Step step;
        const auto tok = ins.operand;
        const auto tbl = tok >> 24;
        const auto rid = tok & mask;

        // Handle constrained. <T> callvirt ...
        if (ins.constraint) {
            const auto ctype = classify_type_token(ins.constraint, parent_char);
            if (tbl == 6) {
                const auto& m = core.image.methods.at(rid - 1);
                if (m.type == "System.Object" && m.name == "ToString") {
                    if (ctype == TypeKind::TimeOnly) {
                        // constrained. TimeOnly callvirt Object::ToString() -> TimeOnly::ToString()
                        const auto row = td_time_only & mask;
                        const auto start = t.get(2, row, 5);
                        const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
                        const Method* target = nullptr;
                        for (uint32_t i = start; i < end; ++i) {
                            const auto& cand = core.image.methods.at(i - 1);
                            if (cand.name == "ToString" && cand.parameter_count == 0) {
                                target = &cand;
                                break;
                            }
                        }
                        require(target != nullptr, "missing TimeOnly::ToString() override");
                        step.kind = Step::Kind::CallBody;
                        step.index = compile_body(*target, 0);
                        step.target = target;
                        return step;
                    }
                    if (ctype == TypeKind::ReadOnlySpanChar || ctype == TypeKind::ReadOnlySpanTChar) {
                        step.kind = Step::Kind::Service;
                        step.service = ServiceOp::RoSpan_ToString;
                        step.target = &m;
                        return step;
                    }
                    if (ctype == TypeKind::SpanTChar) {
                        step.kind = Step::Kind::Service;
                        step.service = ServiceOp::Span_ToString;
                        step.target = &m;
                        return step;
                    }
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
                if (ctype == TypeKind::TChar && owner == "System.IUtfChar`1" && name == "CastFrom") {
                    step.kind = Step::Kind::Service;
                    step.service = ServiceOp::UtfChar_CastFrom;
                    step.arg_size = parent_char;
                    return step;
                }
                if (ctype == TypeKind::TChar && owner == "System.Numerics.INumberBase`1" && name == "CreateTruncating") {
                    step.kind = Step::Kind::Service;
                    step.service = ServiceOp::NumberBase_CreateTruncating;
                    step.arg_size = parent_char;
                    return step;
                }
                if (ctype == TypeKind::TChar && owner == "System.Numerics.IEqualityOperators`3" && name == "op_Equality") {
                    step.kind = Step::Kind::Service;
                    step.service = ServiceOp::EqOps_OpEquality;
                    step.arg_size = parent_char;
                    return step;
                }
            }
            require(false, "unsupported constrained call in TimeOnly formatting graph");
        }

        // Unconstrained call / callvirt / newobj:
        if (tbl == 6) {
            require(rid && rid <= core.image.methods.size(), "invalid CoreLib MethodDef call");
            const auto& m = core.image.methods.at(rid - 1);
            const auto owner = full_typedef_name(t, core.owners.at(m.token));
            return bind_resolved_method(m, owner, m.name, 0, parent_char, static_cast<uint16_t>(ins.op));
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
                } else if (owner == "System.Runtime.CompilerServices.RuntimeHelpers" && m.name == "CreateSpan") {
                    child_char = spec.arguments[0].kind == E::I4 ? 4 :
                                 spec.arguments[0].kind == E::U1 ? 1 :
                                 spec.arguments[0].kind == E::Char ? 2 : 0;
                } else if (owner == "System.String" && m.name == "Create") {
                    child_char = 2; // SpanAction<char, TimeOnly>
                }
            }
            return bind_resolved_method(m, owner, m.name, child_char, parent_char, static_cast<uint16_t>(ins.op));
        }

        if (tbl == 10) {
            std::string owner, name;
            uint8_t esz = 0;
            inspect_member_ref(tok, owner, name, parent_char, esz);
            const auto mr_sig = t.blob(t.get(10, rid, 2));
            if (owner == "System.Collections.Generic.ValueListBuilder`1") {
                const auto& m = find_method_on(td_vlb, name, metadata::ByteReader(core.image.bytes), mr_sig);
                require(esz == 1 || esz == 2, "expected char/byte ValueListBuilder<T>");
                step.kind = Step::Kind::CallBody;
                step.index = compile_body(m, esz);
                step.target = &m;
                return step;
            }
            if (owner == "System.Buffers.SpanAction`2") {
                if (name == ".ctor" && ins.op == 0x73) {
                    step.kind = Step::Kind::DelegateCtor;
                    return step;
                }
                if (name == "Invoke") {
                    step.kind = Step::Kind::Service;
                    step.service = ServiceOp::SpanAction_Invoke;
                    return step;
                }
            }
            if (owner == "System.Span`1") {
                step.kind = Step::Kind::Service;
                step.arg_size = esz ? esz : parent_char;
                const auto sig_data = core.image.bytes.data() + mr_sig.offset;
                const uint8_t pcount = mr_sig.size >= 2 ? sig_data[1] : 0;
                if (name == ".ctor") {
                    require(pcount == 2, "unexpected Span<T>..ctor arity");
                    step.service = (mr_sig.size >= 4 && sig_data[3] == 0x0f) ? ServiceOp::Span_CtorPtr : ServiceOp::Span_CtorRef;
                    return step;
                }
                if (name == "get_Length") { step.service = ServiceOp::Span_GetLength; return step; }
                if (name == "get_Item") { step.service = ServiceOp::Span_GetItem; return step; }
                if (name == "Slice") { step.service = pcount == 1 ? ServiceOp::Span_Slice1 : ServiceOp::Span_Slice2; return step; }
                if (name == "CopyTo") { step.service = ServiceOp::Span_CopyTo; return step; }
                if (name == "TryCopyTo") { step.service = ServiceOp::Span_TryCopyTo; return step; }
                if (name == "op_Implicit") {
                    // T[] -> Span<T> vs Span<T> -> ReadOnlySpan<T>
                    const bool from_array = mr_sig.size >= 4 && sig_data[mr_sig.size - 3] == 0x1d;
                    step.service = from_array ? ServiceOp::Span_OpImplicitArray : ServiceOp::Span_OpImplicitReadOnly;
                    return step;
                }
            }
            if (owner == "System.ReadOnlySpan`1") {
                step.kind = Step::Kind::Service;
                step.arg_size = esz ? esz : parent_char;
                const auto sig_data = core.image.bytes.data() + mr_sig.offset;
                const uint8_t pcount = mr_sig.size >= 2 ? sig_data[1] : 0;
                if (name == ".ctor") {
                    if (pcount == 1) step.service = ServiceOp::RoSpan_CtorRef;
                    else step.service = (mr_sig.size >= 4 && sig_data[3] == 0x0f) ? ServiceOp::RoSpan_CtorPtr : ServiceOp::RoSpan_CtorRef;
                    return step;
                }
                if (name == "get_Length") { step.service = ServiceOp::RoSpan_GetLength; return step; }
                if (name == "get_IsEmpty") { step.service = ServiceOp::RoSpan_GetIsEmpty; return step; }
                if (name == "get_Item") { step.service = ServiceOp::RoSpan_GetItem; return step; }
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
            if (is_unsupported_dt_branch(owner, name)) {
                step.kind = Step::Kind::UnsupportedBranch;
                return step;
            }
        }
        require(false, "unsupported CoreLib call in TimeOnly formatting graph");
        return step;
    }

    Step bind_resolved_method(const Method& m, std::string_view owner, std::string_view name,
                              uint8_t child_char, uint8_t parent_char, uint16_t op) {
        (void)op;
        Step step;
        step.target = &m;
        if (is_unsupported_dt_branch(owner, name)) {
            step.kind = Step::Kind::UnsupportedBranch;
            return step;
        }
        if (should_inline_body(owner, name)) {
            step.kind = Step::Kind::CallBody;
            step.index = compile_body(m, child_char);
            return step;
        }
        step.kind = Step::Kind::Service;
        step.arg_size = child_char ? child_char : parent_char;

        if (owner == "System.String") {
            if (name == "get_Length") { step.service = ServiceOp::String_GetLength; return step; }
            if (name == "get_Chars") { step.service = ServiceOp::String_GetChars; return step; }
            if (name == "GetRawStringData") { step.service = ServiceOp::String_GetRawStringData; return step; }
            if (name == "FastAllocateString") { step.service = ServiceOp::String_FastAllocateString; return step; }
            if (name == "Concat") {
                step.service = m.parameter_count == 2 ? ServiceOp::String_Concat2 : ServiceOp::String_Concat3;
                return step;
            }
        }
        if (owner == "System.MemoryExtensions" && name == "AsSpan") {
            step.service = ServiceOp::MemoryExtensions_AsSpan;
            return step;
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
            if (name == "get_CurrentInfo") { step.service = ServiceOp::Dtfi_GetCurrentInfo; return step; }
            if (name == "get_ShortTimePattern") { step.service = ServiceOp::Dtfi_GetShortTimePattern; return step; }
            if (name == "get_LongTimePattern") { step.service = ServiceOp::Dtfi_GetLongTimePattern; return step; }
            if (name == "get_TimeSeparator") { step.service = ServiceOp::Dtfi_GetTimeSeparator; return step; }
            if (name == "get_AMDesignator") { step.service = ServiceOp::Dtfi_GetAMDesignator; return step; }
            if (name == "get_PMDesignator") { step.service = ServiceOp::Dtfi_GetPMDesignator; return step; }
            if (name == "GetEraName") { step.service = ServiceOp::Dtfi_GetEraName; return step; }
            if (name == "get_Calendar") { step.service = ServiceOp::Dtfi_GetCalendar; return step; }
            if (name == "get_AbbreviatedMonthNames") { step.service = ServiceOp::Dtfi_GetAbbrevMonths; return step; }
            if (name == "get_AbbreviatedDayNames") { step.service = ServiceOp::Dtfi_GetAbbrevDays; return step; }
        }
        if (owner == "System.Globalization.CultureInfo") {
            if (name == "get_InvariantCulture") { step.service = ServiceOp::CultureInfo_GetInvariant; return step; }
            if (name == "get_DateTimeFormat") { step.service = ServiceOp::CultureInfo_GetDateTimeFormat; return step; }
        }
        if (owner == "System.Globalization.Calendar") {
            if (name == "get_ID") { step.service = ServiceOp::Calendar_GetId; return step; }
            if (name == "GetEra") { step.service = ServiceOp::Calendar_GetEra; return step; }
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
        if (owner == "System.Int32" && name == "TryFormat") {
            const auto tree = reader.read(m.token);
            const auto& slots = tree.signature.children;
            require(slots.size() == 5 && slots[1].kind == E::GenericInst && slots[1].children.size() == 2,
                    "unexpected Int32::TryFormat signature");
            step.service = slots[1].children[1].kind == E::U1 ? ServiceOp::Int32_TryFormatBytes : ServiceOp::Int32_TryFormatChars;
            return step;
        }
        if (owner == "System.SR") {
            if (name == "Format") {
                step.service = m.parameter_count == 2 ? ServiceOp::SR_Format1 : ServiceOp::SR_Format2;
                return step;
            }
            step.service = ServiceOp::SR_GetResource;
            step.index = intern_resource(std::string(name));
            return step;
        }
        if (owner == "System.SystemException" && name == ".ctor") {
            step.service = ServiceOp::SystemException_Ctor;
            return step;
        }
        if (owner == "System.Exception" && name == "set_HResult") {
            step.service = ServiceOp::Exception_SetHResult;
            return step;
        }
        if (owner == "System.ThrowHelper") {
            if (name == "ThrowArgumentNullException") { step.service = ServiceOp::Throw_ArgumentNull; return step; }
            if (name == "ThrowArgumentOutOfRangeException") { step.service = ServiceOp::Throw_ArgumentOutOfRange; return step; }
        }
        require(false, "unsupported CoreLib service target in TimeOnly formatting graph");
        return step;
    }

    uint32_t compile_body(const Method& m, uint8_t char_size) {
        const auto key = std::make_pair(m.token, char_size);
        const auto existing = body_map.find(key);
        if (existing != body_map.end()) return existing->second;

        require(bodies.size() < max_bodies, "TimeOnly formatting graph body limit");
        require(m.il_size > 0 && !m.has_sections && bytes + m.il_size <= max_graph_bytes,
                "invalid CoreLib method body in TimeOnly formatting graph");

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

        // Move body into slot BEFORE binding calls so recursive calls (e.g. FormatCustomized) resolve cleanly.
        bodies[idx] = std::move(body);

        // Bind every instruction step.
        std::vector<Step> steps(bodies[idx].fn.code.size());
        for (size_t i = 0; i < bodies[idx].fn.code.size(); ++i) {
            const auto ins = bodies[idx].fn.code[i];
            require(!ins.tail && !ins.read_only && !ins.is_volatile && !ins.alignment,
                    "unsupported prefix in TimeOnly formatting graph");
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
            case 0xfe06: { // ldftn
                require((ins.operand >> 24) == 6, "expected CoreLib MethodDef in ldftn");
                const auto& target = core.image.methods.at((ins.operand & mask) - 1);
                const auto owner = full_typedef_name(t, core.owners.at(target.token));
                require(owner == "System.TimeOnly+<>c", "unexpected ldftn target in TimeOnly");
                step.kind = Step::Kind::MethodPtr;
                step.index = compile_body(target, 2);
                step.target = &target;
                break;
            }
            case 0xd0: { // ldtoken
                step.kind = Step::Kind::TypeToken;
                step.type = classify_type_token(ins.operand, char_size);
                if (step.type == TypeKind::RvaPow10) {
                    const auto data = read_rva_field(pe, t, ins.operand, 32);
                    if (pow10_table.empty()) pow10_table = data;
                    else require(pow10_table == data, "inconsistent Pow10 table RVA");
                }
                break;
            }
            case 0x71: case 0x81: case 0x8c: case 0x8d: case 0xfe15: case 0xfe1c:
                step.kind = Step::Kind::TypeToken;
                step.type = classify_type_token(ins.operand, char_size);
                break;
            default:
                // Verify opcode is in the supported scalar/control/memory set.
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
                case 0xd1: case 0xd2: case 0xd3: case 0xd9: case 0xe0:
                case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: case 0xfe0f:
                    break;
                default:
                    require(false, "unsupported opcode in TimeOnly formatting graph");
                }
                break;
            }
            steps[i] = step;
        }
        bodies[idx].steps = std::move(steps);
        return idx;
    }

    uint32_t compile_dtf_cctor() {
        const auto row = td_dt_format & mask;
        const auto start = t.get(2, row, 5);
        const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
        for (uint32_t i = start; i < end; ++i) {
            const auto& m = core.image.methods.at(i - 1);
            if (m.name == ".cctor") return compile_body(m, 0);
        }
        return UINT32_MAX;
    }
};

}  // namespace time_format
}  // namespace

size_t ManagedCalls::bind_time_format(const typed::Module& source, uint32_t token,
                                      const typed::Call& call, uint32_t constraint) {
    using namespace time_format;
    if (!typed::LinkedTimeFormat::candidate(call)) return 0;
    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* img) {
            return img->assembly_name == name;
        });
    };
    const bool has_core = loaded("System.Private.CoreLib");
    const bool has_runtime = loaded("System.Runtime");
    // Pure bare-load standalone mode (neither System.Runtime nor CoreLib loaded):
    // preserve legacy native DateValue behavior so standalone bare tests remain intact.
    if (!has_core && !has_runtime) return 0;

    // Framework mode: require valid System.Private.CoreLib (refuse cleanly if missing/tampered).
    require(has_core, "missing System.Private.CoreLib for TimeOnly formatting");
    const auto key = std::make_tuple(&source.image, token, constraint);
    if (!index_) index_ = std::make_unique<Index>(images_);
    if (const auto it = index_->time_formats.find(key); it != index_->time_formats.end()) {
        return it->second->bytes();
    }

    const auto& from = *index_->by_image.at(&source.image);
    const auto& st = source.tables;
    const auto rid = token & mask;
    require((token >> 24) == 10 && rid && rid <= st.count(10), "expected MemberRef for TimeOnly formatting");
    const auto mname = std::string(st.string(st.get(10, rid, 1)));
    const auto parent = st.get(10, rid, 0);
    require((parent & 7u) == 1u, "expected TypeRef parent for TimeOnly formatting");
    const auto ref_path = metadata::read_reference_path(st, 0x01000000u | (parent >> 3));
    const auto ref_asm = metadata::read_assembly_ref(source.pe, st, ref_path.assembly_ref);
    require(ref_asm == runtime_identity || ref_asm == core_identity, "invalid TimeOnly formatting assembly");
    require(ref_asm != runtime_identity || has_runtime, "missing System.Runtime facade for TimeOnly formatting");

    // Resolve System.TimeOnly through the registered facade/CoreLib catalog.
    std::string target_type = ref_path.type;
    if (constraint) {
        require((constraint >> 24) == 1u, "expected TypeRef constraint for TimeOnly formatting");
        const auto cpath = metadata::read_reference_path(st, constraint);
        const auto casm = metadata::read_assembly_ref(source.pe, st, cpath.assembly_ref);
        require((casm == runtime_identity || casm == core_identity) && cpath.type == "System.TimeOnly",
                "invalid constrained TimeOnly target");
        target_type = "System.TimeOnly";
    }
    require(target_type == "System.TimeOnly", "expected System.TimeOnly owner");
    const auto resolved = index_->catalog.resolve(from.index, ref_path.assembly_ref, target_type);
    const auto& core_mod = *index_->modules.at(resolved.module);
    require(core_mod.identity == core_identity && !core_mod.module_init && &core_mod.image != &source.image &&
            (!index_->private_scope || index_->registered_framework.count(&core_mod.image)),
            "invalid TimeOnly implementation image");

    // Locate the exact target MethodDef on System.TimeOnly in CoreLib.
    const auto td_token = 0x02000000u | resolved.type_rid;
    const auto td_row = resolved.type_rid;
    const auto mstart = core_mod.tables.get(2, td_row, 5);
    const auto mend = td_row == core_mod.tables.count(2) ? core_mod.tables.count(6) + 1 : core_mod.tables.get(2, td_row + 1, 5);

    EntryKind ek = EntryKind::ToString0;
    const auto& p = call.signature.parameters;
    if (mname == "ToLongTimeString") ek = EntryKind::ToLongTimeString;
    else if (mname == "ToShortTimeString") ek = EntryKind::ToShortTimeString;
    else if (mname == "ToString") {
        if (p.empty()) ek = EntryKind::ToString0;
        else if (p.size() == 1 && p[0] == typed::Type{typed::Kind::String}) ek = EntryKind::ToStringFormat;
        else if (p.size() == 1 && p[0] == typed::Type{typed::Kind::InvariantCulture}) ek = EntryKind::ToStringProvider;
        else if (p.size() == 2) ek = EntryKind::ToStringFormatProvider;
        else require(false, "unsupported TimeOnly.ToString overload");
    } else if (mname == "TryFormat") {
        ek = p[0] == typed::Type{typed::Kind::ByteSpan} ? EntryKind::TryFormatBytes : EntryKind::TryFormatChars;
    } else {
        require(false, "unsupported TimeOnly formatting method");
    }

    metadata::MethodSignatureReader core_reader(core_mod.pe, core_mod.tables);
    const uint32_t td_span = find_typedef(core_mod.tables, "System", "Span`1");
    const uint32_t td_rospan = find_typedef(core_mod.tables, "System", "ReadOnlySpan`1");
    const uint32_t td_ifp = find_typedef(core_mod.tables, "System", "IFormatProvider");

    const Method* entry_method = nullptr;
    for (uint32_t i = mstart; i < mend; ++i) {
        const auto& m = core_mod.image.methods.at(i - 1);
        if (m.name != mname) continue;
        if (m.calling_convention != 0x20u || m.parameter_count != p.size()) continue;
        const auto sig = core_reader.read(m.token);
        const auto& s = sig.signature.children;
        bool match = false;
        if (ek == EntryKind::ToLongTimeString || ek == EntryKind::ToShortTimeString || ek == EntryKind::ToString0) {
            match = s.size() == 1 && s[0].kind == E::String;
        } else if (ek == EntryKind::ToStringFormat) {
            match = s.size() == 2 && s[0].kind == E::String && s[1].kind == E::String;
        } else if (ek == EntryKind::ToStringProvider) {
            match = s.size() == 2 && s[0].kind == E::String && s[1].kind == E::Class && s[1].type_token == td_ifp;
        } else if (ek == EntryKind::ToStringFormatProvider) {
            match = s.size() == 3 && s[0].kind == E::String && s[1].kind == E::String &&
                    s[2].kind == E::Class && s[2].type_token == td_ifp;
        } else {
            const auto elem = ek == EntryKind::TryFormatBytes ? E::U1 : E::Char;
            match = s.size() == 5 && s[0].kind == E::Boolean &&
                    s[1].kind == E::GenericInst && s[1].children.size() == 2 &&
                    s[1].children[0].type_token == td_span && s[1].children[1].kind == elem &&
                    s[2].kind == E::ByRef && s[2].children.size() == 1 && s[2].children[0].kind == E::I4 &&
                    s[3].kind == E::GenericInst && s[3].children.size() == 2 &&
                    s[3].children[0].type_token == td_rospan && s[3].children[1].kind == E::Char &&
                    s[4].kind == E::Class && s[4].type_token == td_ifp;
        }
        if (match) {
            require(!entry_method, "ambiguous TimeOnly formatting MethodDef");
            entry_method = &m;
        }
    }
    require(entry_method != nullptr && core_mod.view().owners.at(entry_method->token) == td_token,
            "missing TimeOnly formatting MethodDef in CoreLib");
    // Verify public accessibility on public TimeOnly formatting methods.
    require((entry_method->flags & 7u) == 6u, "TimeOnly formatting target must be public");

    auto graph = std::make_unique<typed::LinkedTimeFormat>();
    graph->kind_ = ek;
    graph->image_ = &core_mod.image;
    Binder binder(core_mod.view(), *graph, graph->bodies_, graph->literals_,
                  graph->two_digits_bytes_, graph->pow10_table_, graph->bytes_);
    graph->entry_index_ = binder.compile_body(*entry_method, 0);
    graph->cctor_index_ = binder.compile_dtf_cctor();
    const auto graph_bytes = graph->bytes_;
    index_->time_formats.emplace(key, std::move(graph));
    return graph_bytes;
}

const typed::LinkedTimeFormat* ManagedCalls::time_format(const Image& source, uint32_t token,
                                                         uint32_t constraint) const {
    if (!index_) return nullptr;
    const auto it = index_->time_formats.find(std::make_tuple(&source, token, constraint));
    return it == index_->time_formats.end() ? nullptr : it->second.get();
}

const typed::LinkedTimeFormat* ManagedCalls::bind_boxed_time_format(const typed::Module& source,
                                                                    uint32_t token, uint8_t slot) {
    using namespace time_format;
    const auto loaded = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* img) {
            return img->assembly_name == name;
        });
    };
    const bool has_core = loaded("System.Private.CoreLib");
    const bool has_runtime = loaded("System.Runtime");
    if (!has_core && !has_runtime) return nullptr;
    require(has_core, "missing System.Private.CoreLib for TimeOnly formatting");
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto key = std::make_pair(&source.image, token);
    if (const auto it = index_->boxed_time_formats.find(key); it != index_->boxed_time_formats.end()) {
        return it->second.get();
    }
    // Locate CoreLib module directly from registered catalog.
    size_t core_idx = SIZE_MAX;
    for (size_t i = 0; i < index_->modules.size(); ++i) {
        const auto& entry = index_->modules[i];
        if (entry->identity == core_identity && !entry->module_init && &entry->image != &source.image) {
            core_idx = i;
            break;
        }
    }
    require(core_idx != SIZE_MAX, "invalid System.Private.CoreLib for TimeOnly formatting");
    const auto& core_mod = *index_->modules[core_idx];
    const uint32_t td_time_only = find_typedef(core_mod.tables, "System", "TimeOnly");
    const uint32_t td_span = find_typedef(core_mod.tables, "System", "Span`1");
    const uint32_t td_rospan = find_typedef(core_mod.tables, "System", "ReadOnlySpan`1");
    const uint32_t td_ifp = find_typedef(core_mod.tables, "System", "IFormatProvider");
    const auto td_row = td_time_only & mask;
    const auto mstart = core_mod.tables.get(2, td_row, 5);
    const auto mend = td_row == core_mod.tables.count(2) ? core_mod.tables.count(6) + 1 : core_mod.tables.get(2, td_row + 1, 5);
    metadata::MethodSignatureReader core_reader(core_mod.pe, core_mod.tables);

    // slot: 0=Object.ToString, 1=IFormattable.ToString, 2=ISpanFormattable.TryFormat, 3=IUtf8SpanFormattable.TryFormat
    const EntryKind ek = slot == 0 ? EntryKind::ToString0 :
                         slot == 1 ? EntryKind::ToStringFormatProvider :
                         slot == 2 ? EntryKind::TryFormatChars : EntryKind::TryFormatBytes;
    const std::string_view wanted = (slot <= 1) ? "ToString" : "TryFormat";
    const Method* entry_method = nullptr;
    for (uint32_t i = mstart; i < mend; ++i) {
        const auto& m = core_mod.image.methods.at(i - 1);
        if (m.name != wanted || m.calling_convention != 0x20u || (m.flags & 7u) != 6u) continue;
        const auto sig = core_reader.read(m.token);
        const auto& s = sig.signature.children;
        bool match = false;
        if (slot == 0) match = s.size() == 1 && s[0].kind == E::String;
        else if (slot == 1) match = s.size() == 3 && s[0].kind == E::String && s[1].kind == E::String && s[2].type_token == td_ifp;
        else {
            const auto elem = slot == 3 ? E::U1 : E::Char;
            match = s.size() == 5 && s[0].kind == E::Boolean &&
                    s[1].kind == E::GenericInst && s[1].children.size() == 2 &&
                    s[1].children[0].type_token == td_span && s[1].children[1].kind == elem &&
                    s[2].kind == E::ByRef && s[2].children.size() == 1 && s[2].children[0].kind == E::I4 &&
                    s[3].kind == E::GenericInst && s[3].children.size() == 2 &&
                    s[3].children[0].type_token == td_rospan && s[3].children[1].kind == E::Char &&
                    s[4].kind == E::Class && s[4].type_token == td_ifp;
        }
        if (match) { entry_method = &m; break; }
    }
    require(entry_method != nullptr, "missing boxed TimeOnly formatting implementation in CoreLib");
    auto graph = std::make_unique<typed::LinkedTimeFormat>();
    graph->kind_ = ek;
    graph->image_ = &core_mod.image;
    Binder binder(core_mod.view(), *graph, graph->bodies_, graph->literals_,
                  graph->two_digits_bytes_, graph->pow10_table_, graph->bytes_);
    graph->entry_index_ = binder.compile_body(*entry_method, 0);
    graph->cctor_index_ = binder.compile_dtf_cctor();
    const auto* ptr = graph.get();
    index_->boxed_time_formats.emplace(key, std::move(graph));
    return ptr;
}

const typed::LinkedTimeFormat* ManagedCalls::boxed_time_format(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto it = index_->boxed_time_formats.find(std::make_pair(&source, token));
    return it == index_->boxed_time_formats.end() ? nullptr : it->second.get();
}
