namespace {

[[noreturn]] void unavailable() { throw StorageError{5, "unsupported component conversion"}; }
[[noreturn]] void cannot_convert() { throw StorageError{6, "System.NotSupportedException"}; }

constexpr Kind primitive_kinds[] = {
    Kind::Void, Kind::Object, Kind::Boolean, Kind::Character, Kind::I8, Kind::U8, Kind::I16,
    Kind::U16, Kind::I32, Kind::U32, Kind::I64, Kind::U64, Kind::F32, Kind::F64, Kind::String
};

Family family_for(Kind kind) {
    for (uint32_t i = 2; i < std::size(primitive_kinds); ++i)
        if (kind == primitive_kinds[i]) return static_cast<Family>(i);
    if (kind == Kind::GuidValue) return Family::Guid;
    if (kind == Kind::DateTime) return Family::Date;
    if (kind == Kind::TimeSpan) return Family::TimeSpan;
    if (kind == Kind::DateOnly) return Family::DateOnly;
    if (kind == Kind::TimeOnly) return Family::TimeOnly;
    if (kind == Kind::DateTimeOffset) return Family::Offset;
    if (kind == Kind::NullableInt) return Family::Nullable;
    if (kind == Kind::Array) return Family::Array;
    return Family::Base;
}

struct Context {
    const Plan& plan;
    Storage& storage;
    StringPool& strings;
    DecimalValues& decimals;
    GuidValues& guids;
    OffsetValues& offsets;

    Kind type(uint32_t bits) const {
        const auto it = plan.types.find(bits);
        if (it != plan.types.end()) return it->second.kind;
        return bits <= UINT16_MAX ? static_cast<Kind>(bits) : Kind::Void;
    }

    Family source(Number arg) const {
        if (arg.kind != Kind::Object) return family_for(arg.kind);
        const auto id = static_cast<uint32_t>(arg.bits);
        if (!id) return Family::Base;
        for (uint32_t i = 2; i < 14; ++i)
            if (storage.boxed(id, primitive_kinds[i])) return static_cast<Family>(i);
        if (storage.boxed(id, Kind::GuidValue)) return Family::Guid;
        if (storage.boxed(id, Kind::TimeSpan)) return Family::TimeSpan;
        return Family::Base;
    }

    Number box(uint8_t tag, uint64_t bits) const {
        const auto kind = primitive_kinds[tag];
        const auto id = tag >= 10 ? storage.box_i64(bits, kind) :
            storage.box(interp::signed_bits(static_cast<uint32_t>(bits)), kind);
        return {Kind::Object, id};
    }

    Number from(Family family, Number arg) const {
        if (family == Family::Nullable) {
            if (!arg.bits && !calendar(arg.kind)) return {Kind::Object, 0};
            if (source(arg) == Family::Int32) return arg;
            if (arg.kind == Kind::String && strings.text(static_cast<uint32_t>(arg.bits)).empty())
                return {Kind::Object, 0};
            family = Family::Int32;
        }
        if (arg.kind != Kind::String || !arg.bits) {
            if (family == Family::String && !arg.bits && !calendar(arg.kind))
                return {Kind::String, strings.create(u"")};
            cannot_convert();
        }
        if (family == Family::String) return arg;
        std::u16string_view input = strings.text(static_cast<uint32_t>(arg.bits));
        if (family != Family::Character || input.size() != 1) {
            while (!input.empty() && space(input.front())) input.remove_prefix(1);
            while (!input.empty() && space(input.back())) input.remove_suffix(1);
        }
        if (family == Family::Boolean) return box(2, parse(input, 2, 10, false));
        if (family == Family::Character) return box(3, input.empty() ? 0 : parse(input, 3, 10, false));
        if (family == Family::Guid) {
            GuidValues::Guid guid;
            if (GuidValues::Guid::parse(input, guid) != bcl::net10::GuidStatus::Success) invalid();
            return {Kind::Object, storage.box_guid(guid.to_byte_array(true))};
        }
        if (family == Family::TimeSpan) {
            const auto value = parse_component_time_span(input);
            return {Kind::Object, storage.box_i64(value.bits, Kind::TimeSpan)};
        }
        if (family == Family::Date) return parse_component_date(input, Kind::DateTime, offsets);
        if (family == Family::DateOnly) return parse_component_date(input, Kind::DateOnly, offsets);
        if (family == Family::TimeOnly) return parse_component_date(input, Kind::TimeOnly, offsets);
        if (family == Family::Offset) return parse_component_date(input, Kind::DateTimeOffset, offsets);
        if (!numeric(family)) cannot_convert();
        const auto tag = static_cast<uint8_t>(family);
        try {
            if (tag >= 12) return box(tag, scalar_parse(input, 167, tag).bits);
            size_t prefix = 0;
            if (!input.empty() && input[0] == u'#') prefix = 1;
            else if (input.size() >= 2 &&
                     ((input[0] == u'0' && (input[1] == u'x' || input[1] == u'X')) ||
                      (input[0] == u'&' && (input[1] == u'h' || input[1] == u'H')))) prefix = 2;
            const auto value = prefix ? parse(input.substr(prefix), tag, 16, true) :
                                        parse(input, tag, 10, false);
            return box(tag, value);
        } catch (const StorageError& error) {
            if (error.status != 6) throw;
            // BaseNumberConverter wraps conversion failures, including overflow.
            throw StorageError{6, "System.ArgumentException"};
        }
    }

    Number to(Family family, Number arg, Kind destination) const {
        const auto text_result = [&](std::u16string_view value) {
            return Number{Kind::String, strings.create(value)};
        };
        if (family == Family::Nullable) {
            if (!arg.bits && !calendar(arg.kind) && destination != Kind::String) cannot_convert();
            family = Family::Int32;
        }
        const auto target = family_for(destination);
        const bool as_text = destination == Kind::String;
        if (!as_text && (!numeric(family) || target < Family::Boolean || target > Family::Double))
            cannot_convert();
        const auto id = static_cast<uint32_t>(arg.bits);
        const auto kind = source(arg);
        if (calendar(arg.kind)) {
            if (!as_text) cast_error();
            std::u16string_view format;
            if (family == kind) {
                if (family == Family::Offset) {
                    const auto value = offsets.get(arg.bits);
                    if (!value.utc_ticks()) return text_result(u"");
                    if (value.ticks % 864000000000ull == 0) format = u"yyyy-MM-dd zzz";
                } else {
                    const auto ticks = arg.bits & date_tick_mask;
                    if (!ticks) return text_result(u"");
                    if (family == Family::TimeOnly) format = u"t";
                    else if (ticks % 864000000000ull == 0) format = u"yyyy-MM-dd";
                }
            }
            return text_result(date_output(arg, format, offsets));
        }
        if (!id) {
            if (!as_text) cast_error();
            return text_result(u"");
        }
        if (as_text && arg.kind == Kind::String)
            return family == Family::Multiline ? text_result(u"(Text)") : arg;
        if (kind == Family::Guid) {
            if (!as_text) cast_error();
            char16_t buffer[36]{};
            size_t written = 0;
            const auto restored = guids.restore(storage.unbox_guid(id));
            guids.get(restored).try_format({}, buffer, std::size(buffer), written);
            return text_result({buffer, written});
        }
        if (kind == Family::TimeSpan) {
            if (!as_text) cast_error();
            return text_result(interval_output({Kind::TimeSpan, storage.unbox_i64(id, Kind::TimeSpan)}, {}));
        }
        if (kind == Family::Array) {
            if (!as_text) cast_error();
            if (family == Family::Array) return text_result(u"Int32[] Array");
            if (family == Family::Collection) return text_result(u"(Collection)");
            return text_result(u"System.Int32[]");
        }
        if (kind == Family::Base) {
            if (!as_text) cast_error();
            if (arg.kind != Kind::Object || storage.type(id)) unavailable();
            return text_result(u"System.Object");
        }
        const auto src = static_cast<uint8_t>(kind);
        const auto dst = static_cast<uint8_t>(target);
        const auto type = primitive_kinds[src];
        const auto bits = src == 14 ? id : src >= 10 ? storage.unbox_i64(id, type) :
                                           static_cast<uint32_t>(storage.unbox(id, type));
        if (as_text && family == Family::Character && src == 3 && !bits) return text_result(u"");
        if (src == dst) return arg;
        const ConvertArgument data{{type, bits}, 0, 0};
        const auto value = scalar((dst << 8) | src, &data, strings, storage, decimals);
        return as_text ? Number{Kind::String, value} : box(dst, value);
    }
};

}  // namespace

Number Converters::invoke(const Plan& plan, Storage& storage, StringPool& strings, OffsetValues& offsets,
                          DecimalValues& decimals, GuidValues& guids, const Call& call,
                          uint32_t receiver, const std::vector<Number>& args) {
    const Context context{plan, storage, strings, decimals, guids, offsets};
    const auto action = static_cast<Op>(call.id);
    const auto create = [&](Family type) {
        if (instances_.size() >= 4096) throw StorageError{7, "type converter limit"};
        instances_.push_back(type);
        return static_cast<uint32_t>(instances_.size());
    };
    const auto cached = [&](Family type) {
        auto& id = defaults_[static_cast<uint32_t>(type)];
        if (!id) id = create(type);
        return Number{Kind::TypeConverter, id};
    };
    if (action == Op::Create) {
        const auto family = static_cast<Family>(call.owner.token);
        if (family == Family::Nullable) {
            if (!args.at(0).bits) missing();
            if (context.type(static_cast<uint32_t>(args[0].bits)) != Kind::NullableInt) argument();
        }
        return {Kind::TypeConverter, create(family)};
    }
    if (action == Op::ConvertByType) {
        const auto input = args.at(0);
        if (!input.bits && !calendar(input.kind)) missing();
        const auto kind = input.kind == Kind::RuntimeType
            ? context.type(static_cast<uint32_t>(input.bits)) : input.kind;
        const auto family = input.kind == Kind::RuntimeType ? family_for(kind) : context.source(input);
        if (family == Family::Base && (kind != Kind::Object ||
            (input.kind == Kind::Object && storage.type(static_cast<uint32_t>(input.bits))))) unavailable();
        return cached(family);
    }
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    if (call.owner.kind == Kind::ConverterValues) {
        if (action == Op::Count) return {Kind::I32, 2};
        if (action != Op::Item) unavailable();
        const auto index = static_cast<uint32_t>(args.at(0).bits);
        if (index > 1) throw StorageError{6, "System.IndexOutOfRangeException"};
        return context.box(2, index == 0);
    }
    const auto family = instances_.at(receiver - 1);
    const auto boolean_result = [](bool value) { return Number{Kind::I32, value}; };
    switch (action) {
    case Op::NullableType: return {Kind::RuntimeType, static_cast<uint32_t>(Kind::NullableInt)};
    case Op::UnderlyingType: return {Kind::RuntimeType, static_cast<uint32_t>(Kind::I32)};
    case Op::UnderlyingConverter: return cached(Family::Int32);
    case Op::From: return context.from(family, args.back());
    case Op::ToText: return context.to(family, args.back(), Kind::String);
    case Op::To:
        if (!args.back().bits) missing();
        return context.to(family, args.at(args.size() - 2), context.type(static_cast<uint32_t>(args.back().bits)));
    case Op::Valid:
        try {
            if (family == Family::Nullable && !args.back().bits && !calendar(args.back().kind))
                return boolean_result(true);
            context.from(family == Family::Nullable ? Family::Int32 : family, args.back());
            return boolean_result(true);
        } catch (const StorageError& error) {
            if (error.status != 6) throw;
            return boolean_result(false);
        }
    case Op::CanFrom: {
        const auto source = context.type(static_cast<uint32_t>(args.back().bits));
        if (family == Family::Nullable) return boolean_result(source == Kind::String || source == Kind::I32);
        return boolean_result(source == Kind::String && (family == Family::Boolean || family == Family::Character ||
            family == Family::Guid || family == Family::String || family == Family::Date ||
            family == Family::TimeSpan || family == Family::DateOnly ||
            family == Family::TimeOnly || family == Family::Offset || numeric(family)));
    }
    case Op::CanTo: {
        const auto target = family_for(context.type(static_cast<uint32_t>(args.back().bits)));
        return boolean_result(target == Family::String ||
                              ((numeric(family) || family == Family::Nullable) &&
                               target >= Family::Boolean && target <= Family::Double));
    }
    case Op::ValuesSupported: case Op::Exclusive: return boolean_result(family == Family::Boolean);
    case Op::Values: return {Kind::ConverterValues, family == Family::Boolean ? 1u : 0u};
    case Op::CreationSupported: return boolean_result(false);
    case Op::Instance: return {Kind::Object, 0};
    case Op::PropertiesSupported: return boolean_result(family == Family::Array || family == Family::Expandable);
    case Op::Properties:
        if (family == Family::Array || family == Family::Expandable) unavailable();
        return {Kind::DesignService, 0};
    default: unavailable();
    }
}
