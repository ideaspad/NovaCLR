#ifndef NOVACLR_VM_TYPED_TRACE_CONFIGURATION_H
#define NOVACLR_VM_TYPED_TRACE_CONFIGURATION_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/configuration_text.h"
#include "vm/typed/strings.h"

#include <iterator>
#include <string>

namespace novaclr::vm::typed::process_start {
struct ProcessError {
    const char* reason;
    const char16_t* message = nullptr;
    const char16_t* parameter = nullptr;
};
}

namespace novaclr::vm::typed::diagnostics::trace {

using process_start::ProcessError;
inline constexpr auto assembly =
    "System.Diagnostics.TraceSource, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr Type boolean{Kind::ProcessStartInfo, 23};
inline constexpr Type threshold{Kind::ProcessStartInfo, 24};
inline constexpr Type mask{Kind::ProcessStartInfo, 25};
inline constexpr Type base{Kind::ProcessStartInfo, 26};
inline constexpr Type source{Kind::ProcessStartInfo, 27};
inline constexpr Type event_filter{Kind::ProcessStartInfo, 28};
inline constexpr Type source_filter{Kind::ProcessStartInfo, 29};
inline constexpr Type cache{Kind::ProcessStartInfo, 30};
inline constexpr Type switch_args{Kind::ProcessStartInfo, 31};
inline constexpr Type source_args{Kind::ProcessStartInfo, 32};
inline constexpr Type filter{Kind::ProcessStartInfo, 33};

inline bool accepts(Type expected, Type actual) {
    if (expected == base) return actual == boolean || actual == threshold || actual == mask;
    return expected == filter && (actual == event_filter || actual == source_filter);
}

inline Type owner(const Module& module, uint32_t row) {
    struct ClassRef { Type type; std::string_view name; };
    static constexpr ClassRef classes[] = {
        {boolean, "BooleanSwitch"}, {threshold, "TraceSwitch"}, {mask, "SourceSwitch"},
        {base, "Switch"}, {source, "TraceSource"}, {event_filter, "EventTypeFilter"},
        {source_filter, "SourceFilter"}, {cache, "TraceEventCache"}, {filter, "TraceFilter"},
        {switch_args, "InitializingSwitchEventArgs"}, {source_args, "InitializingTraceSourceEventArgs"}
    };
    for (const auto& cls : classes)
        if (assembly_type_ref(module, row, cls.name, "System.Diagnostics", assembly)) return cls.type;
    return {};
}

enum class Op : uint32_t {
    Create, Name, Description, Default, Value, SetValue, Refresh, Level, SetLevel,
    Error, Warning, Info, Verbose, ShouldTrace, DefaultLevel, GetSwitch, SetSwitch,
    Flush, Close, SetSource, CheckFilter, Subject
};

inline bool bind(const BindingRequest& request, Type type, Call& result) {
    constexpr Type text{Kind::String}, integer{Kind::I32}, object{Kind::Object}, objects{Kind::ObjectArray};
    auto shape = request.shape;
    const auto name = request.name;
    const auto project = [&](Op op, Type returned, std::initializer_list<Type> args = {}) {
        result = {{returned, args, true}, type, request.token, Builtin::ProcessStart, static_cast<uint32_t>(op)};
        return true;
    };
    const auto ref = [&](std::string_view expected) {
        uint32_t token = 0;
        return shape.type_ref(token) &&
               assembly_type_ref(request.module, token & 0xffffffu, expected, "System.Diagnostics", assembly);
    };
    if (name == ".ctor") {
        if (type == boolean || type == threshold) {
            if (shape.end({0x20, 2, 1, 14, 14})) return project(Op::Create, {}, {text, text});
            if (shape.end({0x20, 3, 1, 14, 14, 14})) return project(Op::Create, {}, {text, text, text});
        }
        if ((type == mask || type == source || type == source_filter) && shape.end({0x20, 1, 1, 14}))
            return project(Op::Create, {}, {text});
        if (type == mask && shape.end({0x20, 2, 1, 14, 14})) return project(Op::Create, {}, {text, text});
        if (type == source && shape.take({0x20, 2, 1, 14, 0x11}) && ref("SourceLevels") && shape.end())
            return project(Op::Create, {}, {text, integer});
        if (type == event_filter && shape.take({0x20, 1, 1, 0x11}) && ref("SourceLevels") && shape.end())
            return project(Op::Create, {}, {integer});
        if (shape.take({0x20, 1, 1, 0x12})) {
            if (type == switch_args && ref("Switch") && shape.end()) return project(Op::Create, {}, {base});
            if (type == source_args && ref("TraceSource") && shape.end()) return project(Op::Create, {}, {source});
        }
        return false;
    }
    if (type == base) {
        if (shape.end({0x20, 0, 14})) {
            if (name == "get_DisplayName") return project(Op::Name, text);
            if (name == "get_Description") return project(Op::Description, text);
            if (name == "get_DefaultValue") return project(Op::Default, text);
            if (name == "get_Value") return project(Op::Value, text);
        }
        if (name == "set_Value" && shape.end({0x20, 1, 1, 14})) return project(Op::SetValue, {}, {text});
        if (name == "Refresh" && shape.end({0x20, 0, 1})) return project(Op::Refresh, {});
    }
    if (type == boolean) {
        if (name == "get_Enabled" && shape.end({0x20, 0, 2})) return project(Op::Level, integer);
        if (name == "set_Enabled" && shape.end({0x20, 1, 1, 2})) return project(Op::SetLevel, {}, {integer});
    }
    if (type == threshold && shape.end({0x20, 0, 2})) {
        if (name == "get_TraceError") return project(Op::Error, integer);
        if (name == "get_TraceWarning") return project(Op::Warning, integer);
        if (name == "get_TraceInfo") return project(Op::Info, integer);
        if (name == "get_TraceVerbose") return project(Op::Verbose, integer);
    }
    if (type == mask || type == threshold || type == event_filter) {
        const auto level_type = type == threshold ? "TraceLevel" : "SourceLevels";
        if (name == (type == event_filter ? "get_EventType" : "get_Level") &&
            shape.take({0x20, 0, 0x11}) && ref(level_type) && shape.end())
            return project(Op::Level, integer);
        if (name == (type == event_filter ? "set_EventType" : "set_Level") &&
            shape.take({0x20, 1, 1, 0x11}) && ref(level_type) && shape.end())
            return project(Op::SetLevel, {}, {integer});
        if (type == mask && name == "ShouldTrace" && shape.take({0x20, 1, 2, 0x11}) &&
            ref("TraceEventType") && shape.end()) return project(Op::ShouldTrace, integer, {integer});
    }
    if (type == source) {
        if (name == "get_Name" && shape.end({0x20, 0, 14})) return project(Op::Name, text);
        if (name == "get_DefaultLevel" && shape.take({0x20, 0, 0x11}) && ref("SourceLevels") && shape.end())
            return project(Op::DefaultLevel, integer);
        if (name == "get_Switch" && shape.take({0x20, 0, 0x12}) && ref("SourceSwitch") && shape.end())
            return project(Op::GetSwitch, mask);
        if (name == "set_Switch" && shape.take({0x20, 1, 1, 0x12}) && ref("SourceSwitch") && shape.end())
            return project(Op::SetSwitch, {}, {mask});
        if (name == "Flush" && shape.end({0x20, 0, 1})) return project(Op::Flush, {});
        if (name == "Close" && shape.end({0x20, 0, 1})) return project(Op::Close, {});
    }
    if (type == source_filter) {
        if (name == "get_Source" && shape.end({0x20, 0, 14})) return project(Op::Name, text);
        if (name == "set_Source" && shape.end({0x20, 1, 1, 14})) return project(Op::SetSource, {}, {text});
    }
    if ((type == filter || accepts(filter, type)) && name == "ShouldTrace" &&
        shape.take({0x20, 8, 2, 0x12}) && ref("TraceEventCache") && shape.take({14, 0x11}) &&
        ref("TraceEventType") && shape.end({8, 14, 0x1d, 0x1c, 0x1c, 0x1d, 0x1c}))
        return project(Op::CheckFilter, integer, {cache, text, integer, integer, text, objects, object, objects});
    if (type == switch_args && name == "get_Switch" && shape.take({0x20, 0, 0x12}) &&
        ref("Switch") && shape.end()) return project(Op::Subject, base);
    if (type == source_args && name == "get_TraceSource" && shape.take({0x20, 0, 0x12}) &&
        ref("TraceSource") && shape.end()) return project(Op::Subject, source);
    return false;
}

struct Level { std::u16string_view name; uint32_t value; };
inline constexpr Level source_levels[] = {
    {u"Off", 0}, {u"Critical", 1}, {u"Error", 3}, {u"Warning", 7}, {u"Information", 15},
    {u"Verbose", 31}, {u"ActivityTracing", 0xff00}, {u"All", UINT32_MAX}
};
inline constexpr Level trace_levels[] = {
    {u"Off", 0}, {u"Error", 1}, {u"Warning", 2}, {u"Info", 3}, {u"Verbose", 4}
};

using configuration_text::matches;
using configuration_text::trim;

inline bool numeric(std::u16string_view text, uint32_t& value) {
    if (text.empty()) return false;
    const bool negative = text.front() == u'-';
    if (negative || text.front() == u'+') text.remove_prefix(1);
    if (text.empty()) return false;
    const auto limit = negative ? 0x80000000u : 0x7fffffffu;
    bool overflow = false;
    uint32_t magnitude = 0;
    for (const auto c : text) {
        if (c < u'0' || c > u'9') return false;
        const auto digit = static_cast<uint32_t>(c - u'0');
        if (magnitude > (limit - digit) / 10u) overflow = true;
        magnitude = magnitude * 10 + digit;
    }
    if (overflow) throw ProcessError{"System.OverflowException"};
    value = negative ? 0u - magnitude : magnitude;
    return true;
}

inline uint32_t parse(Type type, std::u16string_view raw) {
    auto text = trim(raw);
    if (type == boolean) {
        if (matches(text, u"True")) return 1;
        if (matches(text, u"False")) return 0;
    }
    uint32_t value = 0;
    if (numeric(text, value)) return value;
    if (type == boolean) throw ProcessError{"System.FormatException"};
    if (text.empty()) throw ProcessError{"System.ArgumentException",
        u"Must specify valid information for parsing in the string.", u"value"};
    const auto first = type == mask ? std::begin(source_levels) : std::begin(trace_levels);
    const auto end = type == mask ? std::end(source_levels) : std::end(trace_levels);
    for (;;) {
        const auto comma = text.find(u',');
        const auto part = trim(text.substr(0, comma));
        auto it = first;
        while (it != end && !matches(part, it->name)) ++it;
        if (it == end) throw ProcessError{"System.ArgumentException"};
        value |= it->value;
        if (comma == text.npos) return value;
        text.remove_prefix(comma + 1);
    }
}

inline uint32_t source_text(StringPool& strings, uint32_t value) {
    for (const auto& level : source_levels) {
        if (level.value == value) return strings.create(level.name);
        if (level.value && level.value <= 31 && (level.value | 0xff00u) == value)
            return strings.create(std::u16string(level.name) + u", ActivityTracing");
    }
    const auto signed_value = value > INT32_MAX ? static_cast<int64_t>(value) - 0x100000000LL : value;
    const auto number = std::to_string(signed_value);
    return strings.create(std::u16string(number.begin(), number.end()));
}

// Switches are initialized lazily. Refresh retries the original configuration.
// An invalid Value assignment changes the raw text but keeps the previous level.
class Records {
    struct Entry {
        Type owner;
        uint32_t name = 0, description = 0, initial = 0, text = 0, level = 0, subject = 0;
        bool initialized = false;
    };
    std::vector<Entry> entries_;

    static void configure(Entry& item, uint32_t text, StringPool& strings) {
        item.initialized = true;
        item.text = text;
        if (!text) throw ProcessError{"System.ArgumentNullException", nullptr, item.owner == boolean ? u"s" : u"value"};
        const auto level = parse(item.owner, strings.text(text));
        if (item.owner == threshold) {
            item.level = level > INT32_MAX ? 0 : level > 4 ? 4 : level;
            item.text = strings.create(trace_levels[item.level].name);
        } else item.level = item.owner == boolean ? static_cast<uint32_t>(level != 0) : level;
    }

    uint32_t create(const Call& call, uint32_t first, uint32_t second, uint32_t third, StringPool& strings) {
        Entry item{};
        item.owner = call.owner;
        if (entries_.size() >= 4096 || (item.owner == source && entries_.size() == 4095))
            throw StorageError{7, "trace configuration budget exhausted"};
        const auto count = call.signature.parameters.size();
        if (accepts(base, item.owner)) {
            const auto empty = strings.create(u"");
            item.name = first ? first : empty;
            item.description = item.owner != mask && second ? second : empty;
            if (item.owner == mask) item.initial = count == 2 ? second : strings.create(u"0");
            else item.initial = count == 3 ? third : strings.create(u"0");
        } else if (item.owner == source) {
            if (!first) throw ProcessError{"System.ArgumentNullException", nullptr, u"name"};
            if (strings.text(first).empty())
                throw ProcessError{"System.ArgumentException", u"The value cannot be an empty string.", u"name"};
            item.name = first;
            item.level = second;
            Entry linked{};
            linked.owner = mask;
            linked.name = first;
            linked.initial = source_text(strings, second);
            linked.description = strings.create(u"");
            entries_.push_back(linked);
            item.subject = static_cast<uint32_t>(entries_.size());
        } else if (item.owner == event_filter) item.level = first;
        else if (item.owner == source_filter) {
            if (!first) throw ProcessError{"System.ArgumentNullException", nullptr, u"Source"};
            item.name = first;
        } else if (item.owner == switch_args || item.owner == source_args) item.subject = first;
        else throw StorageError{3, "invalid trace configuration constructor"};
        entries_.push_back(item);
        return static_cast<uint32_t>(entries_.size());
    }

public:
    uint32_t invoke(const Call& call, uint32_t receiver, uint32_t first, uint32_t second,
                    uint32_t third, StringPool& strings) {
        if (!call.id) return create(call, first, second, third, strings);
        if (!receiver) throw StorageError{6, "System.NullReferenceException"};
        if (receiver > entries_.size()) throw StorageError{3, "invalid trace configuration handle"};
        auto& item = entries_[receiver - 1];
        if (item.owner != call.owner && !accepts(call.owner, item.owner))
            throw StorageError{3, "invalid trace configuration owner"};
        const auto op = static_cast<Op>(call.id);
        switch (op) {
        case Op::Name: return item.name;
        case Op::Description: return item.description;
        case Op::Default: return item.initial;
        case Op::DefaultLevel: return item.level;
        case Op::Subject:
        case Op::GetSwitch: return item.subject;
        case Op::SetSwitch:
            if (!first) throw ProcessError{"System.ArgumentNullException", nullptr, u"Switch"};
            if (first > entries_.size() || entries_[first - 1].owner != mask)
                throw StorageError{3, "invalid trace source switch"};
            item.subject = first;
            return 0;
        case Op::SetSource:
            if (!first) throw ProcessError{"System.ArgumentNullException", nullptr, u"Source"};
            item.name = first;
            return 0;
        case Op::CheckFilter:
            if (item.owner == event_filter) return (item.level & third) != 0;
            if (!second) throw ProcessError{"System.ArgumentNullException", nullptr, u"source"};
            return strings.equal(item.name, second);
        case Op::Close:
        case Op::Flush:
            // No listener registration or buffered output in this projection.
            return 0;
        case Op::Refresh: configure(item, item.initial, strings); return 0;
        default: break;
        }
        if (!item.initialized && accepts(base, item.owner)) configure(item, item.initial, strings);
        switch (op) {
        case Op::Value: return item.text;
        case Op::SetValue: configure(item, first, strings); return 0;
        case Op::Level: return item.level;
        case Op::SetLevel:
            if (item.owner == threshold) {
                if (first > 4) throw ProcessError{"System.ArgumentException"};
                item.text = strings.create(trace_levels[first].name);
            }
            item.level = item.owner == boolean ? (first & 0xffu) : first;
            return 0;
        case Op::Error: return item.level >= 1;
        case Op::Warning: return item.level >= 2;
        case Op::Info: return item.level >= 3;
        case Op::Verbose: return item.level >= 4;
        case Op::ShouldTrace: return (item.level & first) != 0;
        default: throw StorageError{3, "invalid trace configuration operation"};
        }
    }
};

}  // namespace novaclr::vm::typed::diagnostics::trace

#endif

