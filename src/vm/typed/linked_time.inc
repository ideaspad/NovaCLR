// Included by linked_scalar.cpp. The bits belong to the existing DateTime
// and TimeSpan slots. All extraction and arithmetic stay in the managed body.
namespace linked_time {

using Name = std::string_view;
constexpr Type pair_type{Kind::ValueTuple, 2};
constexpr Type pair_address{Kind::ValueTupleAddress, 2};
constexpr Type wide_pair_type{Kind::IntPair, linked_i8_pair};

struct Projection {
    Name owner;
    Kind value;
    Kind address;
    uint32_t attributes;
    Name field;
    uint32_t access;
    uint8_t tag;
    LinkedField slot;
};

constexpr Projection layouts[] = {
    {"System.DateTime", Kind::DateTime, Kind::DateTimeAddress, 0x102101, "_dateData", 0x23, 11, LinkedField::DateData},
    {"System.DateTimeOffset", Kind::DateTimeOffset, Kind::DateTimeOffsetAddress, 0x102101,
     "_offsetMinutes", 0x21, 8, LinkedField::OffsetMinutes},
    {"System.TimeSpan", Kind::TimeSpan, Kind::TimeSpanAddress, 0x102109, "_ticks", 0x23, 10, LinkedField::TimeTicks},
    {"System.DateOnly", Kind::DateOnly, Kind::DateOnlyAddress, 0x100109, "_dayNumber", 0x21, 9, LinkedField::DateNumber},
    {"System.TimeOnly", Kind::TimeOnly, Kind::TimeOnlyAddress, 0x100109, "_ticks", 0x21, 11, LinkedField::ClockTicks}
};

const Projection* layout(Name owner) {
    for (const auto& entry : layouts)
        if (entry.owner == owner) return &entry;
    return nullptr;
}

Type receiver(Name owner) {
    if (owner == "System.Int128") return linked_int128_address;
    const auto* entry = layout(owner);
    return {entry ? entry->address : Kind::Void};
}

struct Conversion {
    Name owner;
    Name name;
    Name argument;
    Name result;
    uint16_t flags;
    uint8_t locals;
    uint8_t scalar = 9;
    bool with_kind = false;
};

// A missing result name denotes a scalar return. Named value slots are
// resolved in the declaring module of the signature.
constexpr Conversion conversions[] = {
    {"System.DateOnly", "FromDateTime", "System.DateTime", "System.DateOnly", 0x96, 0},
    {"System.TimeOnly", "FromDateTime", "System.DateTime", "System.TimeOnly", 0x96, 1},
    {"System.TimeOnly", "FromTimeSpan", "System.TimeSpan", "System.TimeOnly", 0x96, 0},
    {"System.TimeOnly", "Add", "System.TimeSpan", "System.TimeOnly", 0x86, 0},
    {"System.DateOnly", "ToDateTime", "System.TimeOnly", "System.DateTime", 0x86, 0},
    {"System.DateOnly", "ToDateTime", "System.TimeOnly", "System.DateTime", 0x86, 0, 9, true},
    {"System.DateTime", "SpecifyKind", "System.DateTime", "System.DateTime", 0x96, 0, 9, true},
    {"System.DateOnly", "Equals", "System.DateOnly", {}, 0x1e6, 0, 2},
    {"System.DateOnly", "CompareTo", "System.DateOnly", {}, 0x1e6, 0, 8},
    {"System.TimeOnly", "Equals", "System.TimeOnly", {}, 0x1e6, 0, 2},
    {"System.TimeOnly", "CompareTo", "System.TimeOnly", {}, 0x1e6, 0, 8},
    {"System.DateOnly", "DayNumberFromDateTime", "System.DateTime", {}, 0x91, 0},
    {"System.DateTime", "Equals", "System.DateTime", {}, 0x1e6, 0, 2},
    {"System.DateTimeOffset", "ToOffset", "System.TimeSpan", "System.DateTimeOffset", 0x86, 0},
    {"System.DateTimeOffset", "ValidateOffset", "System.TimeSpan", {}, 0x91, 1, 8},
    {"System.DateTimeOffset", "Add", "System.TimeSpan", "System.DateTimeOffset", 0x86, 1},
    {"System.DateTimeOffset", "Subtract", "System.TimeSpan", "System.DateTimeOffset", 0x86, 1},
    {"System.DateTimeOffset", "CompareTo", "System.DateTimeOffset", {}, 0x1e6, 1, 8},
    {"System.DateTimeOffset", "Equals", "System.DateTimeOffset", {}, 0x1e6, 0, 2},
    {"System.DateTimeOffset", "EqualsExact", "System.DateTimeOffset", {}, 0x86, 0, 2},
    {"System.DateTime", "CompareTo", "System.DateTime", {}, 0x1e6, 0, 8},
    {"System.DateTime", "Add", "System.TimeSpan", "System.DateTime", 0x86, 0},
    {"System.DateTime", "Subtract", "System.TimeSpan", "System.DateTime", 0x86, 0},
    {"System.TimeSpan", "Add", "System.TimeSpan", "System.TimeSpan", 0x86, 0},
    {"System.TimeSpan", "Subtract", "System.TimeSpan", "System.TimeSpan", 0x86, 0},
    {"System.TimeSpan", "Equals", "System.TimeSpan", {}, 0x1e6, 0, 2},
    {"System.TimeSpan", "Divide", "System.TimeSpan", {}, 0x86, 0, 13},
    {"System.TimeSpan", "CompareTo", "System.TimeSpan", {}, 0x1e6, 0, 8}
};

const Conversion* conversion(Name owner, Name name, uint32_t count) {
    for (const auto& entry : conversions)
        if (entry.owner == owner && entry.name == name && count == (entry.with_kind ? 2u : 1u)) return &entry;
    return nullptr;
}

struct StaticOperation {
    uint16_t flags = 0;
    uint8_t count = 0;
    uint8_t result = 0;
    uint8_t parameter = 0x11;
    uint8_t locals = 0;
    uint16_t implementation = 0;
    uint8_t second = 0;

    uint8_t parameter_at(unsigned index) const {
        if (index == 1 && second) return second;
        // In compound factories only days and hours are Int32. The
        // remaining components, down to microseconds, are all Int64.
        return parameter == 10 && index + 4u < count ? 8 : parameter;
    }
};

StaticOperation static_operation(Name owner, Name name, const Bytes& sig, bool internal = false) {
    if (owner == "System.DateTime") {
        if (name == "Equals") return {0x96, 2, 2};
        if (name == "Compare") return {0x96, 2, 8, 0x11, 2};
        if (name == "op_Equality" || name == "op_Inequality") return {0x896, 2, 2};
        if (name == "op_Addition" || name == "op_Subtraction") return {0x896, 2, 0x11};
        return {};
    }
    const bool span = owner == "System.TimeSpan";
    const bool offset = owner == "System.DateTimeOffset";
    if (!span && !offset && owner != "System.DateOnly" && owner != "System.TimeOnly") return {};
    if (!span && !offset && (name == "get_MinValue" || name == "get_MaxValue")) return {0x896, 0, 0x11};
    if (owner == "System.DateOnly" && name == "FromDayNumber") return {0x96, 1, 0x11, 8};
    if (name == "op_Equality" || name == "op_Inequality" ||
        name == "op_LessThan" || name == "op_LessThanOrEqual" ||
        name == "op_GreaterThan" || name == "op_GreaterThanOrEqual") return {0x896, 2, 2};
    if ((offset || owner == "System.TimeOnly") && name == "op_Subtraction") return {0x896, 2, 0x11};
    if (offset) {
        if (name == "FromUnixTimeSeconds" || name == "FromUnixTimeMilliseconds") return {0x96, 1, 0x11, 10, 1};
        if (name == "op_Addition") return {0x896, 2, 0x11};
        if (internal && (name == "ValidateDate" || name == "CreateValidateOffset")) return {0x91, 2, 0x11};
        if (name == "Equals") return {0x96, 2, 2};
        if (name == "Compare") return {0x96, 2, 8, 0x11, 1};
    }
    if (span) {
        if (name == "Equals") return {0x96, 2, 2};
        if (name == "Compare") return {0x96, 2, 8};
        if (name == "FromTicks") return {0x96, 1, 0x11, 10};
        const bool small = name == "FromDays" || name == "FromHours";
        if (small || name == "FromMinutes" || name == "FromSeconds" ||
            name == "FromMilliseconds" || name == "FromMicroseconds") {
            if (sig.size() >= 2 && sig[1] > 1) {
                const uint8_t count = name == "FromDays" ? 6 : name == "FromHours" ? 5 :
                    name == "FromMinutes" ? 4 : name == "FromSeconds" ? 3 : name == "FromMilliseconds" ? 2 : 0;
                if (!count || sig[1] != count) return {};
                return {0x96, count, 0x11, 10};
            }
            // An integral unit and a Double share the name. The binder
            // checks the full signature, including the exact return type.
            if (!sig.empty() && sig.back() == 13) return {0x96, 1, 0x11, 13};
            return {0x96, 1, 0x11, static_cast<uint8_t>(small ? 8 : 10)};
        }
        if (internal && name == "FromUnits") return {0x91, 4, 0x11, 10, 0, 0x100};
        if (internal && name == "Interval") return {0x91, 2, 0x11, 13};
        if (internal && name == "IntervalFromDoubleTicks") return {0x91, 1, 0x11, 13};
        if (name == "op_UnaryPlus" || name == "op_UnaryNegation") return {0x896, 1, 0x11};
        if (name == "op_Addition" || name == "op_Subtraction") return {0x896, 2, 0x11, 0x11, 2};
        if ((name == "op_Multiply" || name == "op_Division") && sig.size() >= 7 && sig[2] == 0x11) {
            // Skip the result token, whose length differs between a
            // MemberRef and a MethodDef. Validate every named slot below.
            size_t pos = 3;
            metadata::accessor::compressed(metadata::ByteReader(sig), pos);
            if (pos >= sig.size()) return {};
            if (name == "op_Multiply" && sig[pos] == 13) return {0x896, 2, 0x11, 13, 0, 0, 0x11};
            return {0x896, 2, 0x11, 0x11, 0, 0, 13};
        }
        if (name == "op_Division") return {0x896, 2, 13};
    }
    return {};
}

bool unix_time(Name name) {
    return name == "ToUnixTimeSeconds" || name == "ToUnixTimeMilliseconds";
}

uint8_t property(Name type, Name name) {
    if (type == "System.DateTimeOffset") {
        if (name == "get_DateTime" || name == "get_UtcDateTime" || name == "get_Offset" ||
            name == "ToUniversalTime") return 0x11;
        if (name == "get_UtcTicks" || unix_time(name)) return 10;
        if (name == "get_TotalOffsetMinutes") return 8;
        // Remaining wall-clock properties delegate to DateTime using
        // get_ClockDateTime. Kind belongs to the returned DateTime only.
        return name == "get_Kind" ? 0 : property("System.DateTime", name);
    }
    if (type == "System.DateOnly") {
        if (name == "get_DayOfWeek") return 0x11;
        if (name == "get_Year" || name == "get_Month" || name == "get_Day" || name == "get_DayOfYear" ||
            name == "get_DayNumber") return 8;
    }
    if (type == "System.TimeOnly") {
        if (name == "get_Ticks") return 10;
        if (name == "ToTimeSpan") return 0x11;
        if (name == "get_Hour" || name == "get_Minute" || name == "get_Second" ||
            name == "get_Millisecond" || name == "get_Microsecond" || name == "get_Nanosecond") return 8;
    }
    if (type == "System.DateTime") {
        if (name == "get_Ticks") return 10;
        if (name == "get_Kind" || name == "get_DayOfWeek" || name == "get_TimeOfDay" ||
            name == "get_Date") return 0x11;
        if (name == "get_Year" || name == "get_Month" || name == "get_Day" ||
            name == "get_DayOfYear" || name == "get_Hour" || name == "get_Minute" ||
            name == "get_Second" || name == "get_Millisecond" || name == "get_Microsecond" ||
            name == "get_Nanosecond") return 8;
    }
    if (type == "System.TimeSpan") {
        if (name == "Negate" || name == "Duration") return 0x11;
        if (name == "get_Ticks") return 10;
        if (name == "get_Days" || name == "get_Hours" || name == "get_Minutes" ||
            name == "get_Seconds" || name == "get_Milliseconds" || name == "get_Microseconds" ||
            name == "get_Nanoseconds") return 8;
        if (name == "get_TotalDays" || name == "get_TotalHours" || name == "get_TotalMinutes" ||
            name == "get_TotalSeconds" || name == "get_TotalMilliseconds" ||
            name == "get_TotalMicroseconds" || name == "get_TotalNanoseconds") return 13;
    }
    return 0;
}

bool named(const Module& module, uint32_t token, Name name) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    const auto type = module.classes.find(token);
    return token >> 24 == 2 && row && row <= t.count(2) && type != module.classes.end() &&
           !type->second.enclosing && t.string(t.get(2, row, 2)) == "System" &&
           t.string(t.get(2, row, 1)) == name;
}

bool value_type(const Module& module, uint32_t owner, Name name, uint32_t flags, bool generic = false) {
    if (!named(module, owner, name)) return false;
    const auto& type = module.classes.at(owner);
    return type.attributes == flags && type.generic == generic && named(module, type.base, "ValueType");
}

struct OffsetLayout {
    uint32_t date = 0;
    uint32_t minutes = 0;
    uint32_t data = 0;
};

bool offset_layout(const Module& module, uint32_t owner, OffsetLayout& fields);

// A different instance field, a class size override, or an explicit offset
// invalidates the projection even if the old field name is still present.
uint32_t storage(const Module& module, uint32_t owner, const Projection& entry) {
    if (entry.value == Kind::DateTimeOffset) {
        OffsetLayout fields;
        return offset_layout(module, owner, fields) ? fields.minutes : 0;
    }
    const auto& t = module.tables;
    if (!value_type(module, owner, entry.owner.substr(7), entry.attributes)) return 0;
    const auto row = owner & 0xffffffu;
    const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
    uint32_t field = 0;
    for (auto i = t.get(2, row, 4); i < end; ++i) {
        const auto flags = t.get(4, i, 0);
        if (flags & 0x10u) continue;
        if (field || flags != entry.access || t.string(t.get(4, i, 1)) != entry.field ||
            blob(module, 4, i, 2) != Bytes{6, entry.tag}) return 0;
        field = 0x04000000u | i;
        const auto declared = module.owners.find(field);
        if (declared == module.owners.end() || declared->second != owner) return 0;
    }
    if (!field) return 0;
    for (uint32_t i = 1; i <= t.count(15); ++i) {
        const auto size = entry.tag == 2 ? 1u : entry.tag == 3 ? 2u :
            (entry.tag == 8 || entry.tag == 9 || entry.tag == 12) ? 4u : 8u;
        if (t.get(15, i, 2) == row && (t.get(15, i, 0) || (t.get(15, i, 1) && t.get(15, i, 1) != size))) return 0;
    }
    for (uint32_t i = 1; i <= t.count(16); ++i)
        if (t.get(16, i, 1) == (field & 0xffffffu)) return 0;
    return field;
}

uint32_t local_type(const Bytes& sig, size_t& pos) {
    const auto coded = metadata::accessor::compressed(metadata::ByteReader(sig), pos);
    if ((coded & 3u) || !(coded >> 2) || (coded >> 2) > 0xffffffu) return 0;
    return 0x02000000u | (coded >> 2);
}

bool calendar_shift(Name name) {
    return name == "AddMonths" || name == "AddYears";
}

bool unsigned_locals(const Module& module, const Method& method, uint8_t count) {
    const auto row = method.local_signature & 0xffffffu;
    if (method.local_count != count || method.local_signature >> 24 != 17 || !row || row > module.tables.count(17))
        return false;
    const auto locals = blob(module, 17, row, 0);
    if (locals.size() != count + 2u || locals[0] != 7 || locals[1] != count) return false;
    for (size_t i = 2; i < locals.size(); ++i)
        if (locals[i] != 11) return false;
    return true;
}

// DateTime.Deconstruct has two distinct byref value slots. Resolve both
// against the defining CoreLib before admitting any write to a caller slot.
bool date_pair_signature(const Bytes& sig, const Module* module = nullptr) {
    if (sig.size() < 9 || sig[0] != 0x20 || sig[1] != 2 || sig[2] != 1) return false;
    size_t pos = 3;
    for (const auto name : {"System.DateOnly", "System.TimeOnly"}) {
        if (pos + 3 > sig.size() || sig[pos++] != 0x10 || sig[pos++] != 0x11) return false;
        if (module) {
            if (!storage(*module, local_type(sig, pos), *layout(name))) return false;
        } else {
            const auto type = metadata::accessor::compressed(metadata::ByteReader(sig), pos);
            if ((type & 3u) != 1 || !(type >> 2) || (type >> 2) > 0xffffffu) return false;
        }
    }
    return pos == sig.size();
}

bool component_signature(Name type, const Bytes& sig) {
    if (sig.size() < 3 || sig[0] != 0x20 || sig[2] != 1 || sig.size() != 3u + 2u * sig[1]) return false;
    if (type == "System.TimeOnly") {
        if (sig[1] < 2 || sig[1] > 5) return false;
    } else if (type == "System.DateTime") {
        if (sig[1] != 3 && sig[1] != 4) return false;
    } else if (type != "System.DateOnly" || sig[1] != 3) return false;
    for (size_t pos = 3; pos < sig.size(); pos += 2)
        if (sig[pos] != 0x10 || sig[pos + 1] != 8) return false;
    return true;
}

// Public date and clock wrappers can forward an output directly or pass
// a signed local to a nested helper. Verify every Param.Out independently.
bool date_parts(const Module& module, const Method& method, LinkedSignature& result) {
    const bool clock = method.type == "System.TimeOnly" && method.name == "Deconstruct";
    const bool date = method.type == "System.DateTime" && method.name == "Deconstruct";
    const bool split = date || clock || (method.type == "System.DateOnly" && method.name == "Deconstruct");
    const bool time = method.type == "System.DateTime" && method.name == "GetTime";
    if ((!split && !time && (method.type != "System.DateTime" || method.name != "GetDate")) ||
        !linked_core_module(module) || !method.il_size || method.has_sections ||
        method.impl_flags != (time ? 0x100u : 0u) ||
        !storage(module, module.owners.at(method.token), *layout(method.type))) return false;
    const bool instance = method.calling_convention == 0x20;
    const auto sig = signature(module.image, method);
    const Type output{Kind::ByRef};
    LinkedSignature slots;
    if (date && instance && method.parameter_count == 2) {
        if (method.flags != 0x86 || method.local_count || !date_pair_signature(sig, &module)) return false;
        slots = {{{}, {{Kind::DateOnlyAddress}, {Kind::TimeOnlyAddress}}, true}, 1, {0x10, 0x10}, 0, 3};
    } else if (instance) {
        if (!component_signature(method.type, sig) || method.flags != (split ? 0x86u : 0x83u)) return false;
        const auto count = sig[1];
        if (time) {
            if (!unsigned_locals(module, method, count)) return false;
        } else {
            const auto locals = clock && count == 5 ? 5u : split && !date && count != 2 ? 1u : 0u;
            if (((!split || date) && count != 3) || method.local_count != locals) return false;
        }
        slots = {{{}, std::vector<Type>(count, output), true}, 1, Bytes(count, 0x10), 0, (1u << count) - 1};
    } else {
        if (split || time || method.calling_convention || method.flags != 0x91u || method.local_count != 5 ||
            sig != Bytes{0, 4, 1, 11, 0x10, 8, 0x10, 8, 0x10, 8} ||
            method.local_signature >> 24 != 17 ||
            blob(module, 17, method.local_signature & 0xffffffu, 0) != Bytes{7, 5, 9, 9, 11, 9, 9}) return false;
        slots = {{{}, {{Kind::I64}, output, output, output}, false}, 1, {11, 0x10, 0x10, 0x10}, 0, 14};
    }
    if (!linked_integer_outputs(module, method, slots)) return false;
    result = std::move(slots);
    return true;
}

bool calendar_method(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.type != "System.DateTime" || !calendar_shift(method.name) || method.flags != 0x91 ||
        method.impl_flags || method.calling_convention || method.has_sections || method.parameter_count != 2 ||
        !method.il_size || !linked_core_module(module)) return false;
    const auto sig = signature(module.image, method);
    const auto owner = module.owners.at(method.token);
    size_t pos = 3;
    if (!storage(module, owner, *layout(method.type)) || sig.size() < 7 ||
        sig[0] || sig[1] != 2 || sig[2] != 0x11 || local_type(sig, pos) != owner ||
        pos >= sig.size() || sig[pos++] != 0x11 || pos == sig.size() || local_type(sig, pos) != owner ||
        pos + 1 != sig.size() || sig[pos] != 8) return false;
    result = {{{Kind::DateTime}, {{Kind::DateTime}, {Kind::I32}}, false}, 0x11, {0x11, 8}};
    return true;
}

#include "vm/typed/linked_int128.inc"

bool signed_tick_local(const Module& module, const Method& method);

// Bound properties return an instance through a private constructor.
// Operators read the physical field of each by-value argument, never a byref.
bool static_method(const Module& module, const Method& method, bool internal, LinkedSignature& result) {
    if (internal && !method.calling_convention && method.type == "System.DateTime") {
        if (calendar_shift(method.name)) return calendar_method(module, method, result);
        if (method.name == "GetDate") return date_parts(module, method, result);
    }
    if (internal && !method.calling_convention && int128_method(module, method, result)) return true;
    const auto* entry = layout(method.type);
    if (!entry || method.calling_convention || method.has_sections || !method.il_size ||
        !linked_core_module(module)) return false;
    const auto sig = signature(module.image, method);
    const auto op = static_operation(method.type, method.name, sig, internal);
    if (!op.flags || method.flags != op.flags || method.impl_flags != op.implementation ||
        method.local_count != op.locals) return false;
    const auto owner = module.owners.at(method.token);
    if (!storage(module, owner, *entry) || sig.size() < 4 || sig[0] ||
        sig[1] != op.count || method.parameter_count != op.count || sig[2] != op.result) return false;
    if (op.locals && module.locals(method) != std::vector<Type>(op.locals, Type{Kind::I64})) return false;
    size_t pos = 3;
    if (entry->value == Kind::DateTimeOffset && op.parameter == 10) {
        if (local_type(sig, pos) != owner || pos + 1 != sig.size() || sig[pos] != 10 ||
            !signed_tick_local(module, method)) return false;
        result = {{{Kind::DateTimeOffset}, {{Kind::I64}}, false}, 0x11, {10}};
        return true;
    }
    if ((entry->value == Kind::DateTime || entry->value == Kind::DateTimeOffset) && op.result == 0x11) {
        // The validators both consume a wall-clock DateTime and a duration.
        // ValidateDate returns a UTC DateTime, CreateValidateOffset the wrapper.
        const auto returned = local_type(sig, pos);
        if (pos >= sig.size() || sig[pos++] != 0x11 || pos == sig.size()) return false;
        const auto first = local_type(sig, pos);
        const bool create = method.name == "CreateValidateOffset";
        const bool validate = method.name == "ValidateDate";
        const auto& left = validate || create ? *layout("System.DateTime") : *entry;
        if (validate || create) {
            if (returned != (create ? owner : first) || !storage(module, first, left)) return false;
        } else if (first != owner) return false;
        const bool difference = !create && returned != first;
        const auto& span = *layout("System.TimeSpan");
        if ((difference && (method.name != "op_Subtraction" || !storage(module, returned, span))) ||
            pos >= sig.size() || sig[pos++] != 0x11 || pos == sig.size()) return false;
        const auto right = local_type(sig, pos);
        if (pos != sig.size() || (difference ? right != first : !storage(module, right, span))) return false;
        result = {{{difference ? span.value : create ? entry->value : left.value},
            {{left.value}, {difference ? left.value : span.value}}, false}, 0x11, {0x11, 0x11}};
        return true;
    }
    if (entry->value == Kind::DateOnly && op.parameter == 8) {
        if (sig[2] != 0x11 || local_type(sig, pos) != owner || pos + 1 != sig.size() || sig[pos] != 8)
            return false;
        result = {{{Kind::DateOnly}, {{Kind::I32}}, false}, 0x11, {8}};
        return true;
    }
    Type value{op.result == 13 ? Kind::F64 : Kind::I32};
    if (op.result == 0x11) {
        const auto type = local_type(sig, pos);
        if (!op.count ? type != owner : !storage(module, type, *layout("System.TimeSpan"))) return false;
        value = {op.count ? Kind::TimeSpan : entry->value};
    }
    LinkedSignature slots{{value, {}, false}, op.result, {}};
    for (uint8_t i = 0; i < op.count; ++i) {
        const auto tag = op.parameter_at(i);
        if (pos >= sig.size() || sig[pos++] != tag) return false;
        if (tag == 0x11 && (pos >= sig.size() || local_type(sig, pos) != owner)) return false;
        slots.parameters.push_back(tag);
        slots.signature.parameters.push_back({tag == 8 ? Kind::I32 : tag == 10 ? Kind::I64 :
                                              tag == 13 ? Kind::F64 : entry->value});
    }
    if (pos != sig.size()) return false;
    result = std::move(slots);
    return true;
}

bool conversion_method(const Module& module, const Method& method, bool internal, LinkedSignature& result) {
    const auto* shape = conversion(method.type, method.name, method.parameter_count);
    if (!shape || method.impl_flags || !method.il_size || method.has_sections ||
        !linked_core_module(module)) return false;
    const auto sig = signature(module.image, method);
    const auto owner = module.owners.at(method.token);
    if (sig.size() < 5 || method.calling_convention != sig[0] || sig[1] != method.parameter_count ||
        !storage(module, owner, *layout(shape->owner))) return false;
    size_t pos = 2;
    const Conversion difference{shape->owner, "Subtract", shape->owner, "System.TimeSpan", 0x86, 0};
    constexpr Conversion add{"System.DateTimeOffset", "Add", "System.DateTime", "System.DateTimeOffset", 0x81, 0};
    if ((method.type == "System.DateTime" || method.type == "System.DateTimeOffset") &&
        method.name == difference.name && sig[pos] == 0x11) {
        size_t start = pos + 1;
        if (local_type(sig, start) != owner) shape = &difference;
    } else if (method.type == add.owner && method.name == add.name && method.flags == add.flags) {
        shape = &add;
    }
    const bool instance = !(shape->flags & 0x10);
    if ((!internal && (shape->flags & 7) != 6) || method.flags != shape->flags ||
        sig[0] != (instance ? 0x20 : 0) || method.local_count != shape->locals) return false;
    const auto named_slot = [&](Name name, Type& value) {
        const auto* entry = layout(name);
        if (!entry || pos == sig.size() || sig[pos++] != 0x11 || pos == sig.size()) return false;
        const auto type = local_type(sig, pos);
        if ((name == shape->owner && type != owner) || !storage(module, type, *entry)) return false;
        value = {entry->value};
        return true;
    };
    Type returned{shape->scalar == 13 ? Kind::F64 : Kind::I32}, argument;
    if (shape->result.empty()) {
        if (sig[pos++] != shape->scalar) return false;
    } else if (!named_slot(shape->result, returned)) return false;
    if (!named_slot(shape->argument, argument)) return false;
    if (shape->with_kind) {
        if (pos >= sig.size() || sig[pos++] != 0x11 || pos == sig.size()) return false;
        const auto kind = local_type(sig, pos);
        if (!named(module, kind, "DateTimeKind") || linked_enum_tag(module, kind) != 8) return false;
    }
    if (pos != sig.size()) return false;
    result = shape->with_kind
        ? LinkedSignature{{returned, {argument, {Kind::I32}}, instance}, sig[2], {0x11, 0x11}}
        : LinkedSignature{{returned, {argument}, instance}, sig[2], {0x11}};
    return true;
}

// Public DateTime overloads with no dependency on the platform leap-second
// cache. MemberRefs use TypeRefs, whereas the resolved CoreLib signature must
// name local definitions with the exact layout. The caller resolves both.
bool date_constructor(const Bytes& sig, const Module* module = nullptr, LinkedSignature* result = nullptr) {
    if (sig.size() < 4 || sig[0] != 0x20 || sig[2] != 1) return false;
    const auto count = sig[1];
    const bool split = sig[3] == 0x11;
    const bool ticks = sig[3] == 10;
    if (split) {
        if (count != 2 && count != 3) return false;
    } else if (ticks) {
        if (count != 1 && count != 2) return false;
    } else if (count != 3) return false;

    LinkedSignature slots;
    slots.result = 1;
    slots.signature.instance = true;
    size_t pos = 3;
    for (unsigned i = 0; i < count; ++i) {
        const bool kind = (split && i == 2) || (ticks && i == 1);
        const uint8_t tag = split || kind ? 0x11 : ticks ? 10 : 8;
        if (pos >= sig.size() || sig[pos++] != tag) return false;
        Type value{tag == 10 ? Kind::I64 : Kind::I32};
        if (tag == 0x11) {
            if (pos == sig.size()) return false;
            if (!module) {
                const auto id = metadata::accessor::compressed(metadata::ByteReader(sig), pos);
                if ((id & 3u) != 1 || !(id >> 2) || (id >> 2) > 0xffffffu) return false;
            } else {
                const auto id = local_type(sig, pos);
                if (kind) {
                    if (!named(*module, id, "DateTimeKind") || linked_enum_tag(*module, id) != 8) return false;
                } else {
                    const auto* entry = layout(i ? "System.TimeOnly" : "System.DateOnly");
                    if (!storage(*module, id, *entry)) return false;
                    value = {entry->value};
                }
            }
        }
        if (result) {
            slots.parameters.push_back(tag);
            slots.signature.parameters.push_back(value);
        }
    }
    if (pos != sig.size()) return false;
    if (result) *result = std::move(slots);
    return true;
}

bool public_constructor(Name type, const Bytes& sig) {
    if (type == "System.DateTime") return date_constructor(sig);
    if (type == "System.DateTimeOffset") {
        if (sig.size() < 6 || sig[0] != 0x20 || sig[1] != 2 || sig[2] != 1 || sig[3] != 10 || sig[4] != 0x11)
            return false;
        size_t pos = 5;
        const auto span = metadata::accessor::compressed(metadata::ByteReader(sig), pos);
        return pos == sig.size() && (span & 3u) == 1 && (span >> 2) && (span >> 2) <= 0xffffffu;
    }
    if (sig.size() < 4 || sig[0] != 0x20 || sig[2] != 1 || sig.size() != 3u + sig[1]) return false;
    if ((type == "System.TimeOnly" || type == "System.TimeSpan") && sig[1] == 1) return sig[3] == 10;
    if (type == "System.TimeSpan") {
        if (sig[1] < 3 || sig[1] > 6) return false;
    } else if (type == "System.DateOnly" ? sig[1] != 3 : type != "System.TimeOnly" || sig[1] < 2 || sig[1] > 5)
        return false;
    return std::all_of(sig.begin() + 3, sig.end(), [](uint8_t tag) { return tag == 8; });
}

bool date_unit(Name name) {
    return name == "AddDays" || name == "AddHours" || name == "AddMinutes" ||
           name == "AddSeconds" || name == "AddMilliseconds" || name == "AddMicroseconds";
}

// These instance methods return the declaring value type. The private tick
// helper is only reachable as a callee in the CoreLib graph.
uint8_t offset_tag(Name type, Name name, bool internal) {
    if (calendar_shift(name) &&
        (type == "System.DateOnly" || type == "System.DateTime" || type == "System.DateTimeOffset")) return 8;
    if (type == "System.DateOnly" && name == "AddDays") return 8;
    if (type == "System.TimeSpan" && (name == "Multiply" || name == "Divide")) return 13;
    if (type == "System.DateTime" || type == "System.DateTimeOffset") {
        if (name == "AddTicks") return 10;
        if (date_unit(name)) return 13;
    }
    if (type != "System.TimeOnly") return 0;
    if (name == "AddHours" || name == "AddMinutes") return 13;
    if (internal && name == "AddTicks") return 10;
    return 0;
}

bool object_override(Name type, Name name, const Bytes& sig) {
    if (!layout(type)) return false;
    return (name == "GetHashCode" && sig == Bytes{0x20, 0, 8}) ||
           (name == "Equals" && sig == Bytes{0x20, 1, 2, 0x1c});
}

bool compare_object(Name type, Name name, const Bytes& sig) {
    if (name != "CompareTo" || sig != Bytes{0x20, 1, 8, 0x1c}) return false;
    const auto* entry = layout(type);
    return entry && linked_time_object_order(entry->value);
}

// The out overloads return the new clock and publish the signed day count
// through a separate Int32 cell. A MemberRef can request this shape, but
// only the resolved CoreLib definition can establish the out direction.
uint8_t wrap_tag(Name name, bool internal) {
    if (name == "Add") return 0x11;
    return offset_tag("System.TimeOnly", name, internal);
}

bool wrap_signature(const Bytes& sig, uint8_t tag, const Module* module = nullptr, uint32_t owner = 0) {
    if (!tag || sig.size() < 7 || sig[0] != 0x20 || sig[1] != 2 || sig[2] != 0x11) return false;
    size_t pos = 3;
    const auto named_type = [&](bool clock) {
        if (pos >= sig.size()) return false;
        if (module) {
            const auto token = local_type(sig, pos);
            return clock ? token == owner : storage(*module, token, *layout("System.TimeSpan")) != 0;
        }
        const auto coded = metadata::accessor::compressed(metadata::ByteReader(sig), pos);
        return (coded & 3u) == 1 && (coded >> 2) && (coded >> 2) <= 0xffffffu;
    };
    if (!named_type(true) || pos >= sig.size() || sig[pos++] != tag || (tag == 0x11 && !named_type(false)))
        return false;
    return pos + 2 == sig.size() && sig[pos] == 0x10 && sig[pos + 1] == 8;
}

// The physical DateTime is a nested value, not a standalone ticks slot.
// Match both readonly fields and the actual DateTime storage before any
// getter (including one which happens to read only the offset) is admitted.
bool offset_layout(const Module& module, uint32_t owner, OffsetLayout& fields) {
    if (!value_type(module, owner, "DateTimeOffset", 0x102101)) return false;
    const auto& t = module.tables;
    const auto row = owner & 0xffffffu;
    const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
    for (auto i = t.get(2, row, 4); i < end; ++i) {
        const auto flags = t.get(4, i, 0);
        if (flags & 0x10u) continue;
        const auto token = 0x04000000u | i;
        const auto declared = module.owners.find(token);
        if (flags != 0x21u || declared == module.owners.end() || declared->second != owner) return false;
        const auto name = t.string(t.get(4, i, 1));
        const auto sig = blob(module, 4, i, 2);
        if (name == "_dateTime" && !fields.date && !fields.minutes) {
            size_t pos = 2;
            if (sig.size() < 3 || sig[0] != 6 || sig[1] != 0x11) return false;
            fields.data = storage(module, local_type(sig, pos), *layout("System.DateTime"));
            if (!fields.data || pos != sig.size()) return false;
            fields.date = token;
        } else if (name == "_offsetMinutes" && fields.date && !fields.minutes && sig == Bytes{6, 8}) {
            fields.minutes = token;
        } else return false;
    }
    if (!fields.date || !fields.minutes) return false;
    for (uint32_t i = 1; i <= t.count(15); ++i)
        if (t.get(15, i, 2) == row && (t.get(15, i, 0) || t.get(15, i, 1))) return false;
    for (uint32_t i = 1; i <= t.count(16); ++i) {
        const auto field = 0x04000000u | t.get(16, i, 1);
        if (field == fields.date || field == fields.minutes) return false;
    }
    return true;
}

bool wall_component(Name name) {
    return name != "get_Kind" && property("System.DateTime", name) != 0;
}

bool offset_method(const Module& module, const Method& method, bool internal, LinkedSignature& result) {
    const auto name = method.name;
    const bool helper = internal && name == "get_ClockDateTime";
    const bool universal = name == "ToUniversalTime";
    const auto flags = helper ? 0x881u : (universal || unix_time(name)) ? 0x86u : 0x886u;
    const uint8_t tag = helper ? 0x11 : property(method.type, name);
    if (!tag || method.flags != flags || method.impl_flags || method.parameter_count ||
        method.local_count != (wall_component(name) ? 1u : 0u)) return false;
    OffsetLayout fields;
    if (!offset_layout(module, module.owners.at(method.token), fields)) return false;
    const auto sig = signature(module.image, method);
    if (sig.size() < 3 || sig[0] != 0x20 || sig[1] || sig[2] != tag) return false;
    Type value{tag == 8 ? Kind::I32 : Kind::I64};
    if (tag == 0x11) {
        size_t pos = 3;
        const auto type = local_type(sig, pos);
        if (pos != sig.size()) return false;
        if (universal) {
            if (type != module.owners.at(method.token)) return false;
            value = {Kind::DateTimeOffset};
        } else if (name == "get_DayOfWeek") {
            if (!named(module, type, "DayOfWeek") || linked_enum_tag(module, type) != 8) return false;
            value = {Kind::I32};
        } else {
            const bool duration = name == "get_Offset" || name == "get_TimeOfDay";
            const auto* entry = layout(duration ? "System.TimeSpan" : "System.DateTime");
            const auto field = storage(module, type, *entry);
            if (!field || (!duration && field != fields.data)) return false;
            value = {entry->value};
        }
    } else if (sig.size() != 3) return false;
    result = {{value, {}, true}, tag, {}};
    return true;
}

bool signed_tick_local(const Module& module, const Method& method) {
    const auto row = method.local_signature & 0xffffffu;
    return method.local_count == 1 && (method.local_signature >> 24) == 17 && row && row <= module.tables.count(17) &&
           blob(module, 17, row, 0) == Bytes{7, 1, 10};
}

bool component_constructor_instruction(const LinkedFunction& body, const Instruction& ins) {
    const auto count = body.slots.parameters.size();
    const auto op = ins.op;
    if (op == 0x28) {
        if (ins.operand >> 24 != 6 || !body.module) return false;
        const auto& module = *body.module;
        const auto& callee = definition(module.image, ins.operand);
        if (callee.has_sections || !callee.il_size) return false;
        if (count == 6)
            return callee.type == "System.ThrowHelper" && callee.name == "ThrowArgumentOutOfRange_TimeSpanTooLong" &&
                   callee.flags == 0x93 && !callee.impl_flags && !callee.local_count &&
                   signature(module.image, callee) == Bytes{0, 0, 1};
        if (module.owners.at(callee.token) != body.function.owner) return false;
        if (count == 3)
            return callee.name == "TimeToTicks" && callee.flags == 0x93 && callee.impl_flags == 0x100 &&
                   signed_tick_local(module, callee) && signature(module.image, callee) == Bytes{0, 3, 10, 8, 8, 8};
        return (count == 4 || count == 5) && callee.name == ".ctor" && callee.parameter_count == count + 1;
    }
    // The intermediate overloads append a zero and delegate on the
    // unpublished receiver. Only the six-component body has arithmetic.
    if (count == 4 || count == 5) return op == 0x16;
    if (count != 6) return false;
    if (op == 0x06 || op == 0x0a) return !ins.operand;
    if (op == 0x2f || op == 0x30)
        return ins.target < body.function.code.size() && body.function.code[ins.target].il > ins.il;
    return op == 0x1f || op == 0x20 || op == 0x21 || op == 0x58 || op == 0x5a || op == 0x6a || op == 0x6e;
}

bool forward_constructor(const LinkedFunction& body, const LinkedFunction& target) {
    if (!body.time_ctor() || body.function.owner != target.function.owner) return false;
    const auto count = body.slots.parameters.size();
    if (body.time_kind() == Kind::TimeSpan)
        return (count == 4 || count == 5) && target.slots.parameters == Bytes(count + 1, 8);
    return body.time_kind() == Kind::TimeOnly && count >= 2 && target.slots.parameters == Bytes{11};
}

bool time_method(const Module& module, const Method& method, bool internal, LinkedSignature& result) {
    if (method.has_sections || !method.il_size || method.calling_convention != 0x20 || !linked_core_module(module))
        return false;
    if (internal && method.type == "System.Int128") return int128_method(module, method, result);
    const auto* entry = layout(method.type);
    if (!entry) return false;
    const auto owner = module.owners.at(method.token);
    if (!storage(module, owner, *entry)) return false;
    const bool date = entry->value == Kind::DateTime;
    const bool offset = entry->value == Kind::DateTimeOffset;
    const bool clock = entry->value == Kind::TimeOnly;
    if ((internal && date && (method.name == "GetDate" || method.name == "GetTime")) ||
        ((date || entry->value == Kind::DateOnly || clock) && method.name == "Deconstruct"))
        return date_parts(module, method, result);
    const auto sig = signature(module.image, method);
    if (internal && date && method.name == "AddUnits") {
        // The public wrappers supply both Int64 scale parameters. Keep the
        // split into two Double locals and a signed tick count in CoreLib IL.
        size_t pos = 3;
        if (method.flags != 0x81 || method.impl_flags != 0x100 || method.parameter_count != 3 ||
            method.local_count != 3 || method.local_signature >> 24 != 17 ||
            blob(module, 17, method.local_signature & 0xffffffu, 0) != Bytes{7, 3, 13, 13, 10} ||
            sig.size() < 7 || sig[0] != 0x20 || sig[1] != 3 || sig[2] != 0x11 ||
            local_type(sig, pos) != owner || pos + 3 != sig.size() ||
            sig[pos] != 13 || sig[pos + 1] != 10 || sig[pos + 2] != 10) return false;
        result = {{{Kind::DateTime}, {{Kind::F64}, {Kind::I64}, {Kind::I64}}, true}, 0x11, {13, 10, 10}};
        return true;
    }
    if (clock && method.name == "IsBetween") {
        if (method.flags != 0x86 || method.impl_flags || method.parameter_count != 2 ||
            !unsigned_locals(module, method, 3) || sig.size() < 7 || sig[0] != 0x20 || sig[1] != 2 || sig[2] != 2)
            return false;
        size_t pos = 3;
        for (size_t i = 0; i < 2; ++i) {
            if (pos + 1 >= sig.size() || sig[pos++] != 0x11 || local_type(sig, pos) != owner) return false;
        }
        if (pos != sig.size()) return false;
        result = {{{Kind::I32}, {{Kind::TimeOnly}, {Kind::TimeOnly}}, true}, 2, {0x11, 0x11}};
        return true;
    }
    const bool compare = compare_object(method.type, method.name, sig);
    if (compare || object_override(method.type, method.name, sig)) {
        const bool object = sig[1] == 1;
        // DateTime forwards the unboxed value straight to Compare. The other
        // CompareTo(Object) bodies store it in a local of the declaring type.
        const bool local = compare ? !date : object || date || offset || entry->value == Kind::TimeOnly;
        if (method.flags != (compare ? 0x1e6u : 0xc6u) || method.impl_flags ||
            method.parameter_count != sig[1] || method.local_count != (local ? 1u : 0u)) return false;
        if (object) {
            result = {{{Kind::I32}, {{Kind::Object}}, true}, sig[2], {0x1c}};
        } else {
            if (local && module.locals(method) != std::vector<Type>{{Kind::I64}}) return false;
            result = {{{Kind::I32}, {}, true}, 8, {}};
        }
        return true;
    }
    if (entry->value == Kind::TimeOnly && method.parameter_count == 2 && wrap_tag(method.name, internal)) {
        const auto tag = wrap_tag(method.name, internal);
        if (!wrap_signature(sig, tag, &module, owner) || method.flags != (tag == 10 ? 0x81u : 0x86u) ||
            method.impl_flags || method.local_count != (tag == 10 ? 2u : 0u)) return false;
        if (tag == 10 && module.locals(method) != std::vector<Type>(2, Type{Kind::I64})) return false;
        const auto argument = tag == 0x11 ? Kind::TimeSpan : tag == 13 ? Kind::F64 : Kind::I64;
        LinkedSignature slots{{{Kind::TimeOnly}, {{argument}, {Kind::ByRef}}, true}, 0x11, {tag, 0x10}, 0, 2};
        if (!linked_integer_outputs(module, method, slots)) return false;
        result = std::move(slots);
        return true;
    }
    if (const auto tag = offset_tag(method.type, method.name, internal)) {
        size_t pos = 3;
        const bool temporary = entry->value == Kind::DateOnly && calendar_shift(method.name);
        const bool private_ticks = tag == 10 && entry->value == Kind::TimeOnly;
        if (method.flags != (private_ticks ? 0x81u : 0x86u) || method.impl_flags ||
            method.local_count != (offset || temporary ? 1u : 0u) ||
            method.parameter_count != 1 || sig.size() < 5 || sig[0] != 0x20 || sig[1] != 1 || sig[2] != 0x11 ||
            local_type(sig, pos) != owner || pos + 1 != sig.size() || sig[pos] != tag) return false;
        const auto argument = tag == 13 ? Kind::F64 : tag == 8 ? Kind::I32 : Kind::I64;
        result = {{{entry->value}, {{argument}}, true}, 0x11, {tag}};
        return true;
    }
    if (offset) {
        if (method.name != ".ctor") return offset_method(module, method, internal, result);
        const bool ticks = method.flags == 0x1886;
        if (!ticks && (!internal || method.flags != 0x1881)) return false;
        size_t pos = 5;
        const auto* argument = layout(ticks ? "System.TimeSpan" : "System.DateTime");
        if (method.impl_flags || method.local_count || method.parameter_count != 2 || sig.size() <= pos ||
            sig[0] != 0x20 || sig[1] != 2 || sig[2] != 1 || sig[3] != (ticks ? 10 : 8) || sig[4] != 0x11 ||
            !storage(module, local_type(sig, pos), *argument) || pos != sig.size()) return false;
        result = {{{}, {{ticks ? Kind::I64 : Kind::I32}, {argument->value}}, true}, 1, {sig[3], 0x11}};
        return true;
    }
    if (date && method.name == ".ctor" && method.flags == 0x1886u)
        return !method.impl_flags && !method.local_count && date_constructor(sig, &module, &result) &&
               method.parameter_count == sig[1];
    if (!date && method.name == ".ctor" && public_constructor(method.type, sig)) {
        const bool accumulator = entry->value == Kind::TimeSpan && sig[1] == 6;
        if (method.flags != 0x1886u || method.impl_flags || method.parameter_count != sig[1] ||
            (accumulator ? !signed_tick_local(module, method) : method.local_count != 0))
            return false;
        const Type scalar{sig[3] == 10 ? Kind::I64 : Kind::I32};
        result = {{{}, std::vector<Type>(sig[1], scalar), true}, 1, Bytes(sig[1], sig[3])};
        return true;
    }
    if (internal && method.name == ".ctor") {
        const auto tag = entry->tag;
        const auto flags = entry->value == Kind::TimeSpan ? 0x1886u : entry->value == Kind::TimeOnly ? 0x1883u : 0x1881u;
        if (method.flags != flags || method.impl_flags || method.local_count ||
            method.parameter_count != 1 || sig != Bytes{0x20, 1, 1, tag}) return false;
        result = {{{}, {{tag == 9 ? Kind::I32 : Kind::I64}}, true}, 1, {tag}};
        return true;
    }
    const bool helper = internal && date && (method.name == "get_UTicks" || method.name == "get_InternalKind");
    const bool equivalent = internal && ((entry->value == Kind::DateOnly && method.name == "GetEquivalentDateTime") ||
                                          (clock && method.name == "ToDateTime"));
    const uint8_t tag = equivalent ? 0x11 : helper ? 11 : property(method.type, method.name);
    const bool duration = entry->value == Kind::TimeSpan && tag == 0x11;
    const auto flags = equivalent ? 0x83u : duration || method.name == "ToTimeSpan" ? 0x86u : helper ? 0x881u : 0x886u;
    if (!tag || method.parameter_count || method.flags != flags ||
        method.impl_flags != (method.name == "get_Kind" ? 0x100u : 0u) ||
        sig.size() < 3 || sig[0] != 0x20 || sig[1] || sig[2] != tag) return false;
    Type value{tag == 13 ? Kind::F64 : tag == 8 ? Kind::I32 : Kind::I64};
    if (tag == 0x11) {
        size_t pos = 3;
        const auto type = local_type(sig, pos);
        if (pos != sig.size()) return false;
        if (equivalent || method.name == "get_Date") {
            if (equivalent ? !storage(module, type, *layout("System.DateTime")) : type != owner) return false;
            value = {Kind::DateTime};
        } else if (duration || method.name == "get_TimeOfDay" || method.name == "ToTimeSpan") {
            if (!storage(module, type, *layout("System.TimeSpan"))) return false;
            value = {Kind::TimeSpan};
        } else {
            if (!named(module, type, method.name == "get_Kind" ? "DateTimeKind" : "DayOfWeek") ||
                linked_enum_tag(module, type) != 8) return false;
            value = {Kind::I32};
        }
    } else if (sig.size() != 3) return false;
    result = {{value, {}, true}, tag, {}};
    return true;
}

// A static factory has no receiver. Its returned DateTime and the local
// borrowed by the parent getter must both resolve to the actual CoreLib type.
bool date_factory(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.type != "System.DateTime" || method.name != "CreateUnchecked" || method.flags != 0x93 ||
        method.impl_flags || method.calling_convention || method.has_sections || !method.il_size ||
        method.parameter_count != 1 || method.local_count || !linked_core_module(module)) return false;
    const auto owner = module.owners.at(method.token);
    const auto sig = signature(module.image, method);
    size_t pos = 3;
    if (!storage(module, owner, *layout(method.type)) || sig.size() < 5 || sig[0] || sig[1] != 1 || sig[2] != 0x11 ||
        local_type(sig, pos) != owner || pos + 1 != sig.size() || sig[pos] != 10) return false;
    result = {{{Kind::DateTime}, {{Kind::I64}}, false}, 0x11, {10}};
    return true;
}

std::vector<Type> time_locals(const LinkedFunction& body) {
    const auto& method = *body.function.method;
    if (body.time_conversion() && method.type == "System.DateTimeOffset" && method.name == "ValidateOffset" &&
        signed_tick_local(*body.module, method)) return {{Kind::I64}};
    const bool copy = body.clock_copy();
    if (method.local_count != (copy ? 5u : 1u) || method.local_signature >> 24 != 17) return {};
    const bool date = (body.time_kind() == Kind::DateOnly &&
        (method.name == "get_Year" || method.name == "get_Month" || method.name == "get_Day" ||
         method.name == "get_DayOfYear" || calendar_shift(method.name) || method.name == "Deconstruct")) ||
        (body.time_kind() == Kind::TimeOnly && body.date_parts() && !copy) ||
        (body.time_kind() == Kind::DateTimeOffset && (wall_component(method.name) || calendar_shift(method.name) ||
            method.name == "Add" || method.name == "Subtract" || method.name == "AddTicks" || date_unit(method.name)));
    const bool span = body.time_conversion() && body.slots.signature.result == Type{Kind::TimeOnly};
    const bool equals = body.time_object_argument();
    if (!date && !span && !equals && !copy) return {};
    const auto& module = *body.module;
    const auto row = method.local_signature & 0xffffffu;
    if (!row || row > module.tables.count(17)) return {};
    const auto sig = blob(module, 17, row, 0);
    const auto* entry = layout(equals || copy ? Name(method.type) :
                               date ? Name("System.DateTime") : Name("System.TimeSpan"));
    size_t pos = 3;
    if (!entry || sig.size() <= 3 || sig[0] != 7 || sig[1] != method.local_count || sig[2] != 0x11) return {};
    const auto type = local_type(sig, pos);
    if (((equals || copy) && type != body.function.owner) || !storage(module, type, *entry)) return {};
    if (copy) {
        // The five-output clock overload copies the receiver and stages four
        // components before committing them in the original IL write order.
        if (sig.size() != pos + 4) return {};
        for (; pos < sig.size(); ++pos)
            if (sig[pos] != 8) return {};
    }
    if (pos != sig.size()) return {};
    std::vector<Type> locals(method.local_count, Type{Kind::I32});
    locals.front() = {entry->value};
    return locals;
}

// Preserve the closed element tag across DivRem, its constructor and both
// fields. A UInt32 tuple and an Int64 tuple cannot share their storage shape.
bool tuple_layout(const Module& module, uint32_t owner) {
    if (!value_type(module, owner, "ValueTuple`2", 0x102101u, true) ||
        metadata::MethodSignatureReader(module.pe, module.tables).type_arity(owner) != 2) return false;
    const auto& t = module.tables;
    const auto row = owner & 0xffffffu;
    const auto first = t.get(2, row, 4);
    const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
    if (end < first || end - first != 2) return false;
    for (uint8_t n = 0; n < 2; ++n) {
        const auto field = first + n;
        if (t.get(4, field, 0) != 6 || t.string(t.get(4, field, 1)) != (n ? "Item2" : "Item1") ||
            blob(module, 4, field, 2) != Bytes{6, 0x13, n}) return false;
    }
    return true;
}

uint32_t pair(const Module& module, const Bytes& sig, size_t& pos, bool open, uint8_t element) {
    if (pos + 3 > sig.size() || sig[pos++] != 0x15 || sig[pos++] != 0x11) return 0;
    const auto owner = local_type(sig, pos);
    if (!open && linked_tuple_address(element) == Type{}) return 0;
    const auto args = open ? Bytes{2, 0x13, 0, 0x13, 1} : Bytes{2, element, element};
    if (!tuple_layout(module, owner) || sig.size() - pos < args.size() ||
        !std::equal(args.begin(), args.end(), sig.begin() + pos)) return 0;
    pos += args.size();
    return owner;
}

uint32_t pair_owner(const Module& module, uint32_t member, bool open, uint8_t element) {
    const auto row = member & 0xffffffu;
    const auto& t = module.tables;
    if (member >> 24 != 10 || !row || row > t.count(10)) return 0;
    const auto coded = t.get(10, row, 0);
    if ((coded & 7u) != 4) return 0;
    const auto spec = blob(module, 27, coded >> 3, 0);
    size_t pos = 0;
    const auto owner = pair(module, spec, pos, open, element);
    return pos == spec.size() ? owner : 0;
}

bool div_rem(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.type != "System.Math" || method.name != "DivRem" || method.flags != 0x96 ||
        method.impl_flags != 0x100 || method.has_sections || !method.il_size ||
        method.parameter_count != 2 || method.calling_convention || !linked_core_module(module)) return false;
    const auto sig = signature(module.image, method);
    size_t pos = 2;
    if (sig.size() < 8 || sig[0] != 0 || sig[1] != 2) return false;
    const auto element = sig.back();
    if (element != 9 && element != 10) return false;
    if (!pair(module, sig, pos, false, element) || sig.size() != pos + 2 || sig[pos] != element) return false;
    if (element == 10)
        result = {{wide_pair_type, {{Kind::I64}, {Kind::I64}}, false}, linked_i8_pair, {10, 10}};
    else
        result = {{pair_type, {{Kind::I32}, {Kind::I32}}, false}, 0xf2, {9, 9}};
    return true;
}

bool sincos_method(const Module& module, const Method& method, LinkedSignature& result) {
    if (method.name != "SinCos" || method.flags != 0x96 || method.impl_flags != 0x100 || method.has_sections ||
        !method.il_size || method.parameter_count != 1 || method.calling_convention ||
        method.local_count != 2 || !linked_core_module(module)) return false;
    const auto sig = signature(module.image, method);
    const auto owner = linked_sincos_result(method.type, method.name, sig);
    if (owner >> 24 != 2 || !tuple_layout(module, owner)) return false;
    const auto tag = sig.back();
    const Type number{tag == 12 ? Kind::F32 : Kind::F64};
    if (module.locals(method) != std::vector<Type>{number, number}) return false;
    result = {{{Kind::NativePair, tag}, {number}, false}, 0x15, {tag}};
    return true;
}

bool tuple_definition(const Module& module, const Method& method) {
    if (method.type != "System.ValueTuple`2" || method.name != ".ctor" || method.flags != 0x1886 ||
        method.impl_flags || method.has_sections || !method.il_size || method.local_count ||
        method.parameter_count != 2 || method.calling_convention != 0x20 || !linked_core_module(module) ||
        !tuple_layout(module, module.owners.at(method.token)) ||
        signature(module.image, method) != Bytes{0x20, 2, 1, 0x13, 0, 0x13, 1}) return false;
    return true;
}

bool tuple_method(const Module& module, const Method& method, uint8_t element, LinkedSignature& result) {
    if (!tuple_definition(module, method) || linked_tuple_address(element) == Type{}) return false;
    const Type word{element == 12 ? Kind::F32 : element == 13 ? Kind::F64 :
                    element == 10 ? Kind::I64 : Kind::I32};
    result = {{{}, {word, word}, true}, 1, {element, element}};
    return true;
}

bool tuple_method(const Module& module, const Method& method, const Bytes& fields, LinkedSignature& result) {
    if (fields.size() != 2) return false;
    const auto shape = linked_integer_tuple_tag(fields);
    if (!shape) return fields[0] == fields[1] && tuple_method(module, method, fields[0], result);
    if (!tuple_definition(module, method)) return false;
    const auto field = [&](size_t index) {
        return metadata::record_shape::is_tuple(shape) ? mixed_field(shape, index) : Type{Kind::I32};
    };
    result = {{{}, {field(0), field(1)}, true}, 1, fields};
    return true;
}

const Method* tuple_constructor(const LinkedFunction& body, uint32_t token) {
    const auto& module = *body.module;
    LinkedSignature checked;
    if (!div_rem(module, *body.function.method, checked) &&
        !sincos_method(module, *body.function.method, checked)) return nullptr;
    const auto element = checked.parameters.front();
    const auto owner = pair_owner(module, token, false, element);
    const auto& t = module.tables;
    if (!owner || t.string(t.get(10, token & 0xffffffu, 1)) != ".ctor" ||
        blob(module, 10, token & 0xffffffu, 2) != Bytes{0x20, 2, 1, 0x13, 0, 0x13, 1}) return nullptr;
    const auto row = owner & 0xffffffu;
    const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
    const Method* found = nullptr;
    for (auto i = t.get(2, row, 5); i < end; ++i) {
        const auto& target = definition(module.image, 0x06000000u | i);
        if (!tuple_method(module, target, element, checked)) continue;
        if (found) return nullptr;
        found = &target;
    }
    return found;
}

bool field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    if (body.function.method->type == "System.Int128") return int128_field(body, ins, edge);
    if (ins.op == 0x7e) {
        // IntervalFromDoubleTicks can return the existing immutable value.
        // Only the public static initonly FieldDef on the checked owner is valid.
        const auto& fn = body.function;
        const auto& module = *body.module;
        const auto& t = module.tables;
        const auto row = ins.operand & 0xffffffu;
        const auto owner = module.owners.find(ins.operand);
        if (fn.method->type != "System.TimeSpan" || fn.method->name != "IntervalFromDoubleTicks" ||
            !valid_linked_internal(body) || ins.operand >> 24 != 4 || !row || row > t.count(4) ||
            owner == module.owners.end() || owner->second != fn.owner || t.get(4, row, 0) != 0x36 ||
            t.string(t.get(4, row, 1)) != "MaxValue") return false;
        const auto sig = blob(module, 4, row, 2);
        size_t pos = 2;
        if (sig.size() < 3 || sig[0] != 6 || sig[1] != 0x11 || local_type(sig, pos) != fn.owner ||
            pos != sig.size()) return false;
        edge.kind = LinkedKind::LoadField;
        edge.field = LinkedField::TimeSpanMaximum;
        edge.signature.result = {Kind::TimeSpan};
        return true;
    }
    if (body.time_kind() == Kind::DateTimeOffset) {
        OffsetLayout fields;
        if (!valid_linked_internal(body) || !offset_layout(*body.module, body.function.owner, fields)) return false;
        if (body.time_ctor()) {
            const bool date = ins.operand == fields.date;
            if (body.offset_ticks_ctor() || ins.op != 0x7d || (!date && ins.operand != fields.minutes)) return false;
            edge.kind = LinkedKind::StoreField;
            edge.field = date ? LinkedField::OffsetDate : LinkedField::OffsetMinutes;
            edge.signature = {{}, {body.receiver, {date ? Kind::DateTime : Kind::I32}}, false};
            return true;
        }
        if (ins.op == 0x7c && ins.operand == fields.date) {
            edge.field = LinkedField::OffsetDate;
            edge.signature = {linked_offset_date_address, {body.receiver}, false};
        } else if (ins.op == 0x7b && ins.operand == fields.date) {
            edge.field = LinkedField::OffsetDate;
            edge.signature = {{Kind::DateTime}, {body.receiver}, false};
        } else if (ins.op == 0x7b && ins.operand == fields.data) {
            edge.field = LinkedField::OffsetDateData;
            edge.signature = {{Kind::I64}, {linked_offset_date_address}, false};
        } else if (ins.op == 0x7b && ins.operand == fields.minutes) {
            edge.field = LinkedField::OffsetMinutes;
            edge.signature = {{Kind::I32}, {body.receiver}, false};
        } else return false;
        edge.kind = LinkedKind::LoadField;
        return true;
    }
    if (ins.op == 0x81 && body.date_pair()) {
        const auto& module = *body.module;
        const auto* entry = layout(named(module, ins.operand, "DateOnly") ? "System.DateOnly" : "System.TimeOnly");
        if (!valid_linked_internal(body) || !storage(module, ins.operand, *entry)) return false;
        edge.kind = LinkedKind::StoreValue;
        edge.signature = {{}, {{entry->address}, {entry->value}}, false};
        return true;
    }
    if (ins.op == 0x71 &&
        (body.time_kind() == Kind::TimeSpan || body.time_kind() == Kind::DateTime || body.clock_copy()) &&
        ins.operand == body.function.owner &&
        body.function.method->name != ".ctor" && valid_linked_internal(body)) {
        edge.kind = LinkedKind::LoadValue;
        edge.signature = {{body.time_kind()}, {body.receiver}, false};
        return true;
    }
    if (ins.op == 0x7c) {
        // Borrow the exact storage field of the checked enclosing value.
        // The unsigned date and clock fields use different address tags.
        const auto address = body.time_storage_address(0);
        const auto* entry = layout(body.function.method->type);
        if (!entry || address == Type{} || address.token != entry->tag || !valid_linked_internal(body) ||
            !ins.operand || ins.operand != storage(*body.module, body.function.owner, *entry)) return false;
        edge.kind = LinkedKind::LoadField;
        edge.field = entry->slot;
        edge.signature = {address, {{entry->address}}, false};
        return true;
    }
    if (ins.op != 0x7b && ins.op != 0x7d) return false;
    const bool store = ins.op == 0x7d;
    const auto& module = *body.module;
    const auto& fn = body.function;
    const auto& method = *fn.method;
    const auto& t = module.tables;
    if (body.time_interval_factory() || body.date_duration()) {
        // Read the assembly-visible field of the by-value parameter. Its
        // TypeDef must be the actual argument token in the current module.
        if (store || !valid_linked_internal(body)) return false;
        const auto sig = signature(module.image, method);
        size_t pos = 3;
        if (local_type(sig, pos) != fn.owner || pos >= sig.size() || sig[pos++] != 0x11) return false;
        if (body.time_static() && (pos == sig.size() || local_type(sig, pos) != fn.owner ||
            pos >= sig.size() || sig[pos++] != 0x11)) return false;
        if (pos == sig.size()) return false;
        const auto type = local_type(sig, pos);
        const auto& span = *layout("System.TimeSpan");
        if (pos != sig.size() || (span.access & 7u) != 3 || ins.operand != storage(module, type, span)) return false;
        edge.field = span.slot;
        edge.signature = {{Kind::I64}, {{span.value}}, false};
    } else if ((body.time_receiver() || body.time_static()) && ins.operand >> 24 == 4) {
        const auto* entry = layout(method.type);
        if (!entry || !valid_linked_internal(body) || store != (method.name == ".ctor") ||
            ins.operand != storage(module, fn.owner, *entry)) return false;
        if (body.time_static() && (store || fn.signature.parameters.empty() ||
                                   fn.signature.parameters.front() != Type{entry->value})) return false;
        edge.field = entry->slot;
        const Type word{entry->tag == 9 ? Kind::I32 : Kind::I64};
        const auto receiver = body.time_static() ? Type{entry->value} : body.receiver;
        edge.signature = store ? Signature{{}, {body.receiver, word}, false} :
                                 Signature{word, {receiver}, false};
    } else {
        const bool wide = store ? body.receiver == linked_i8_pair_address : body.time_wrap();
        if (store) {
            if (!body.time_tuple_ctor() || !linked_value_ctor(body)) return false;
        } else if (wide) {
            if (method.name != "AddTicks" || !valid_linked_internal(body)) return false;
        } else if (body.date_parts()) {
            if (fn.signature.instance || !valid_linked_internal(body)) return false;
        } else if (method.type != "System.DateTime" || method.name != "GetYear" ||
                   signature(module.image, method) != Bytes{0, 1, 8, 11} || !linked_core_module(module) ||
                   !storage(module, fn.owner, *layout(method.type))) return false;
        const uint8_t element = store ? body.arguments.declaring.front() : wide ? 10 : 9;
        const auto owner = pair_owner(module, ins.operand, store, element);
        if (!owner || (store && owner != fn.owner)) return false;
        const auto row = ins.operand & 0xffffffu;
        const auto name = t.string(t.get(10, row, 1));
        if ((name != "Item1" && name != "Item2") ||
            blob(module, 10, row, 2) != Bytes{6, 0x13, static_cast<uint8_t>(name == "Item2")}) return false;
        edge.field = name == "Item1" ? LinkedField::TupleItem1 : LinkedField::TupleItem2;
        const Type word{wide ? Kind::I64 : Kind::I32};
        edge.signature = store ? Signature{{}, {body.receiver, fn.signature.parameters.at(name == "Item2" ? 1 : 0)}, false} :
                                 Signature{word, {wide ? wide_pair_type : pair_type}, false};
    }
    edge.kind = store ? LinkedKind::StoreField : LinkedKind::LoadField;
    return true;
}

}  // namespace linked_time
