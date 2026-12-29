// SqlString packs the immutable StringPool id, SqlCompareOptions and LCID
// into the value. This does not retain a pointer to a managed object.
namespace sql_text {
constexpr uint32_t linguistic = 1 | 2 | 8 | 16;
constexpr uint32_t binary = 0xc000;
inline uint32_t id(Cell value) { return static_cast<uint32_t>(value.value.bits); }
inline uint32_t options(Cell value) { return static_cast<uint32_t>(value.value.bits >> 32) & 0xffffu; }
inline uint32_t lcid(Cell value) { return static_cast<uint32_t>(value.value.bits >> 48); }
inline Cell make(uint32_t value, uint32_t locale = 127, uint32_t flags = 25) {
    if (flags & ~(linguistic | binary)) throw StorageError{6, "System.ArgumentOutOfRangeException"};
    if (locale > 65535) throw StorageError{5, "unsupported SQL locale"};
    if (!value) return {};
    return scalar(value | (uint64_t{flags} << 32) | (uint64_t{locale} << 48));
}

inline void compatible(Cell a, Cell b) {
    if (lcid(a) != lcid(b) || options(a) != options(b))
        throw StorageError{6, "System.Data.SqlTypes.SqlTypeException"};
}

inline int compare(Cell a, Cell b, StringPool& strings) {
    if (!a.present || !b.present) return int(a.present) - int(b.present);
    compatible(a, b);
    if (lcid(a) != 127 || (options(a) & binary))
        throw StorageError{5, "SQL comparison requires invariant linguistic options"};
    const auto trimmed = [&](Cell value) {
        const auto& s = strings.text(id(value));
        const auto n = s.find_last_not_of(u' ') + 1;
        return n == s.size() ? id(value) : strings.create(std::u16string_view(s).substr(0, n));
    };
    // Existing invariant collation checks its repertoire before comparing.
    const auto result = strings.culture(StringOp::Compare, 0, {trimmed(a), trimmed(b), options(a) & 1u});
    return !result ? 0 : result > INT32_MAX ? -1 : 1;
}

inline Cell format(Cell value, uint32_t source, StringPool& strings, DecimalValues& decimals) {
    if (!value.present) return {};
    if (source == money) {
        const auto number = currency::decimal(decimals, value.value.bits);
        auto text = decimals.format(static_cast<uint32_t>(number.bits));
        for (unsigned i = 0; i < 2 && !text.empty() && text.back() == u'0'; ++i) text.pop_back();
        return make(strings.create(text));
    }
    const auto input = value_of(source, value);
    const auto key = static_cast<uint32_t>(Interpolation::Scalar) + source;
    return make(strings.create(interpolation_scalar(key, input.value, {})));
}

inline Cell convert(Cell value, uint32_t target, StringPool& strings, DecimalValues& decimals) {
    if (!value.present) return {};
    if (target == Boolean || target == Single || target == Double) return parse(target, id(value), strings);
    const auto& text = strings.text(id(value));
    if (target == money) return scalar(currency::from_decimal(decimals, decimals.parse(text, 383).bits));
    return scalar(normalize(target, scalar_parse(text, 7, static_cast<uint8_t>(target)).bits));
}

inline Cell evaluate(const Call& call, Cell self, const Cell* args, StringPool& strings, DecimalValues& decimals) {
    const auto member = static_cast<Member>(call.id);
    const auto instance_call = call.signature.instance;
    const auto a = instance_call ? self : args[0];
    const auto b = instance_call ? args[0] : args[1];
    switch (member) {
    case Member::OptionMap:
        if (id(a) & ~linguistic) throw StorageError{6, "System.ArgumentOutOfRangeException"};
        return integer(id(a));
    case Member::Constructor: case Member::TextInput:
        return make(id(args[0]), call.signature.parameters.size() > 1 ? id(args[1]) : 127,
                    call.signature.parameters.size() > 2 ? id(args[2]) : 25);
    case Member::ToText:
        return format(a, instance_call ? call.owner.token : call.signature.parameters.front().token, strings, decimals);
    case Member::ReadText: case Member::ToScalar:
        return convert(a, call.signature.result.token, strings, decimals);
    case Member::IsNull: return integer(!a.present);
    case Member::Clone: return a;
    case Member::Value: case Member::Lcid: case Member::Options:
        if (!a.present) throw StorageError{6, "System.Data.SqlTypes.SqlNullValueException"};
        if (member == Member::Lcid) return integer(lcid(a));
        if (member == Member::Options) return integer(options(a));
        return {{Kind::String, id(a)}, true};
    case Member::Equals: return integer(compare(a, b, strings) == 0);
    case Member::Compare: return integer(static_cast<uint32_t>(compare(a, b, strings)));
    case Member::Concat:
        if (!a.present || !b.present) return {};
        compatible(a, b);
        return make(strings.concat(id(a), id(b)), lcid(a), options(a));
    default: break;
    }
    if (!a.present || !b.present) return {};
    const auto diff = compare(a, b, strings);
    switch (static_cast<Op>(call.id)) {
    case Op::Less: return scalar(diff < 0);
    case Op::Greater: return scalar(diff > 0);
    case Op::LessEqual: return scalar(diff <= 0);
    case Op::GreaterEqual: return scalar(diff >= 0);
    case Op::Equal: return scalar(diff == 0);
    case Op::Unequal: return scalar(diff != 0);
    default: throw StorageError{3, "invalid SqlString operation"};
    }
}
}  // namespace sql_text
