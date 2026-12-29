#ifndef NOVACLR_VM_TYPED_DIAGNOSTICS_H
#define NOVACLR_VM_TYPED_DIAGNOSTICS_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/diagnostic_metadata.h"
#include "vm/typed/strings.h"

#include "vm/typed/date_value.h"
#include "vm/typed/meter_listener.h"
#include "vm/typed/trace_configuration.h"

namespace novaclr::vm::typed::diagnostics {

// Unstarted Activity and option records have no ambient context or clock.
// These are exact invocation-local reference projections, not OS handles.
inline constexpr Type activity{Kind::ProcessStartInfo, 2};
inline constexpr Type source_options{Kind::ProcessStartInfo, 3};
inline constexpr Type meter_options{Kind::ProcessStartInfo, 4};
inline constexpr Type activity_source{Kind::ProcessStartInfo, 34};
inline constexpr Type meter{Kind::ProcessStartInfo, 35};
inline constexpr Type listener{Kind::ProcessStartInfo, 36};
inline constexpr Type diagnostic_source{Kind::ProcessStartInfo, 37};
inline constexpr auto max_token = metric::histogram.token;

inline bool accepts(Type expected, Type actual) {
    if (metric::accepts(expected, actual)) return true;
    return attributes::platform_base(expected, actual) || trace::accepts(expected, actual) ||
           (expected == diagnostic_source && actual == listener);
}

inline bool is_attribute(Type type) {
    return type.kind == Kind::ProcessStartInfo && type.token >= attributes::event_type.token &&
           type.token <= attributes::unsupported_guard_type.token;
}

inline constexpr auto identity =
    "System.Diagnostics.DiagnosticSource, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";

inline Type owner(const Module& module, uint32_t row) {
    if (assembly_type_ref(module, row, "Activity", "System.Diagnostics", identity)) return activity;
    if (assembly_type_ref(module, row, "ActivitySourceOptions", "System.Diagnostics", identity)) return source_options;
    if (assembly_type_ref(module, row, "MeterOptions", "System.Diagnostics.Metrics", identity)) return meter_options;
    if (assembly_type_ref(module, row, "ActivitySource", "System.Diagnostics", identity)) return activity_source;
    if (assembly_type_ref(module, row, "Meter", "System.Diagnostics.Metrics", identity)) return meter;
    if (assembly_type_ref(module, row, "DiagnosticListener", "System.Diagnostics", identity)) return listener;
    if (assembly_type_ref(module, row, "DiagnosticSource", "System.Diagnostics", identity)) return diagnostic_source;
    if (auto type = metric::owner(module, row); type.kind != Kind::Void) return type;
    if (auto type = trace::owner(module, row); type.kind != Kind::Void) return type;
    return attributes::owner(module, row);
}

enum class Op : uint32_t {
    Create, Name, Rename, Version, ChangeVersion, Schema, ChangeSchema, Display, SetDisplay,
    Status, SetStatus, Description, AllData, SetAllData, Flags, SetFlags, Recorded, State, SetState,
    Kind, IdFormat, ChangeFormat, NoParent, NoId, NotStarted, AddBaggage, SetBaggage, GetBaggage,
    Dispose, NoSubscribers, NoScope, ForwardActivity, ParentId, RootId, SetParent, Source,
    StartTime, Duration, SetStartTime, SetEndTime, Stop
};

inline bool bind(const BindingRequest& request, Type type, Call& result) {
    if (is_attribute(type)) return attributes::bind(request, type, result);
    if (type.token >= trace::boolean.token && type.token <= trace::filter.token)
        return trace::bind(request, type, result);
    constexpr Type text{Kind::String}, integer{Kind::I32};
    auto shape = request.shape;
    const auto name = request.name;
    const auto project = [&](Op op, Type returned, std::initializer_list<Type> args = {}) {
        result = {{returned, args, true}, type, request.token, Builtin::ProcessStart, static_cast<uint32_t>(op)};
        return true;
    };
    if (type == listener || type == diagnostic_source) {
        constexpr Type object{Kind::Object};
        if (type == listener) {
            if (name == ".ctor" && shape.end({0x20, 1, 1, 14})) return project(Op::Create, {}, {text});
            if (name == "get_Name" && shape.end({0x20, 0, 14})) return project(Op::Name, text);
            if (name == "Dispose" && shape.end({0x20, 0, 1})) return project(Op::Dispose, {});
            if (name == "IsEnabled" && shape.end({0x20, 0, 2})) return project(Op::NoSubscribers, integer);
        }
        if (name == "IsEnabled") {
            if (shape.end({0x20, 1, 2, 14})) return project(Op::NoSubscribers, integer, {text});
            if (shape.end({0x20, 3, 2, 14, 0x1c, 0x1c})) return project(Op::NoSubscribers, integer, {text, object, object});
        }
        uint32_t token = 0;
        if ((name == "OnActivityImport" || name == "OnActivityExport") &&
            shape.take({0x20, 2, 1, 0x12}) && shape.type_ref(token) && shape.end({0x1c}) &&
            owner(request.module, token & 0xffffffu) == activity)
            return project(Op::ForwardActivity, {}, {activity, object});
        return false;
    }
    if (type == activity_source || type == meter) {
        if (name == ".ctor") {
            if (shape.end({0x20, 2, 1, 14, 14})) return project(Op::Create, {}, {text, text});
            uint32_t token = 0;
            const auto options = type == meter ? meter_options : source_options;
            if (shape.take({0x20, 1, 1, 0x12}) && shape.type_ref(token) && shape.end() &&
                owner(request.module, token & 0xffffffu) == options) return project(Op::Create, {}, {options});
        }
        if (name == "Dispose" && shape.end({0x20, 0, 1})) return project(Op::Dispose, {});
        if (type == activity_source && name == "HasListeners" && shape.end({0x20, 0, 2}))
            return project(Op::NoSubscribers, integer);
        if (type == meter && name == "get_Scope" && shape.end({0x20, 0, 0x1c}))
            return project(Op::NoScope, {Kind::Object});
    }
    if (name == ".ctor" && shape.end({0x20, 1, 1, 14})) return project(Op::Create, {}, {text});
    if (type != activity) {
        if (shape.end({0x20, 0, 14})) {
            if (name == "get_Name") return project(Op::Name, text);
            if (name == "get_Version") return project(Op::Version, text);
            if (name == "get_TelemetrySchemaUrl") return project(Op::Schema, text);
        }
        if ((type == source_options || type == meter_options) && shape.end({0x20, 1, 1, 14})) {
            if (name == "set_Name") return project(Op::Rename, {}, {text});
            if (name == "set_Version") return project(Op::ChangeVersion, {}, {text});
            if (name == "set_TelemetrySchemaUrl") return project(Op::ChangeSchema, {}, {text});
        }
        return false;
    }
    if (shape.end({0x20, 0, 14})) {
        if (name == "get_OperationName") return project(Op::Name, text);
        if (name == "get_DisplayName") return project(Op::Display, text);
        if (name == "get_StatusDescription") return project(Op::Description, text);
        if (name == "get_TraceStateString") return project(Op::State, text);
        if (name == "get_Id") return project(Op::NoId, text);
        if (name == "get_ParentId") return project(Op::ParentId, text);
        if (name == "get_RootId") return project(Op::RootId, text);
    }
    if (shape.end({0x20, 0, 2})) {
        if (name == "get_IsAllDataRequested") return project(Op::AllData, integer);
        if (name == "get_Recorded") return project(Op::Recorded, integer);
        if (name == "get_IsStopped" || name == "get_HasRemoteParent") return project(Op::NotStarted, integer);
    }
    if (shape.end({0x20, 1, 1, 14})) {
        if (name == "set_DisplayName") return project(Op::SetDisplay, {}, {text});
        if (name == "set_TraceStateString") return project(Op::SetState, {}, {text});
    }
    if (name == "set_IsAllDataRequested" && shape.end({0x20, 1, 1, 2})) return project(Op::SetAllData, {}, {integer});
    if (name == "GetBaggageItem" && shape.end({0x20, 1, 14, 14})) return project(Op::GetBaggage, text, {text});
    const auto ref = [&](std::string_view expected) {
        uint32_t token = 0;
        return shape.type_ref(token) && assembly_type_ref(request.module, token & 0xffffffu, expected,
                                                         "System.Diagnostics", identity);
    };
    if (shape.end({0x20, 0, 1})) {
        if (name == "Dispose") return project(Op::Dispose, {});
        if (name == "Stop") return project(Op::Stop, {});
    }
    if (name == "get_Source" && shape.take({0x20, 0, 0x12}) && ref("ActivitySource") && shape.end())
        return project(Op::Source, activity_source);
    if (shape.take({0x20, 1, 0x12})) {
        if (!ref("Activity")) return false;
        if (name == "SetIdFormat" && shape.take({0x11}) && ref("ActivityIdFormat") && shape.end())
            return project(Op::ChangeFormat, activity, {integer});
        if (name == "SetParentId" && shape.end({14})) return project(Op::SetParent, activity, {text});
        if ((name == "SetStartTime" || name == "SetEndTime") && shape.take({0x11}) &&
            shape.runtime("DateTime") && shape.end())
            return project(name == "SetStartTime" ? Op::SetStartTime : Op::SetEndTime, activity, {{Kind::DateTime}});
        return false;
    }
    if (shape.take({0x20, 0, 0x11})) {
        if (name == "get_StartTimeUtc" && shape.runtime("DateTime") && shape.end())
            return project(Op::StartTime, {Kind::DateTime});
        if (name == "get_Duration" && shape.runtime("TimeSpan") && shape.end())
            return project(Op::Duration, {Kind::TimeSpan});
        if (name == "get_Status" && ref("ActivityStatusCode") && shape.end()) return project(Op::Status, integer);
        if (name == "get_Kind" && ref("ActivityKind") && shape.end()) return project(Op::Kind, integer);
        if (name == "get_IdFormat" && ref("ActivityIdFormat") && shape.end()) return project(Op::IdFormat, integer);
        if (name == "get_ActivityTraceFlags" && ref("ActivityTraceFlags") && shape.end()) return project(Op::Flags, integer);
        return false;
    }
    if (name == "get_Parent" && shape.take({0x20, 0, 0x12}) && ref("Activity") && shape.end())
        return project(Op::NoParent, activity);
    if (name == "set_ActivityTraceFlags" && shape.take({0x20, 1, 1, 0x11}) && ref("ActivityTraceFlags") && shape.end())
        return project(Op::SetFlags, {}, {integer});
    if (shape.take({0x20, 2, 0x12}) && ref("Activity")) {
        if (name == "SetStatus" && shape.take({0x11}) && ref("ActivityStatusCode") && shape.end({14}))
            return project(Op::SetStatus, activity, {integer, text});
        if (name == "AddBaggage" && shape.end({14, 14})) return project(Op::AddBaggage, activity, {text, text});
        if (name == "SetBaggage" && shape.end({14, 14})) return project(Op::SetBaggage, activity, {text, text});
    }
    return false;
}

class Records {
    struct Entry {
        Type owner;
        uint32_t name = 0, display = 0, status = 0, description = 0, flags = 0, state = 0;
        uint32_t version = 0, schema = 0, format = 0, all_data = 1;
        uint32_t parent = 0, root = 0;
        uint64_t start = 0, duration = 0;
        std::vector<std::pair<uint32_t, uint32_t>> baggage;
    };
    trace::Records trace_;
    std::vector<Entry> entries_;
    uint32_t default_source_ = 0;
    size_t item_count_ = 0;

public:
    uint64_t invoke(const Call& call, uint32_t receiver, uint64_t input, uint32_t second,
                    uint32_t third, StringPool& strings) {
        using process_start::ProcessError;
        const auto first = static_cast<uint32_t>(input);
        if (call.owner.token >= trace::boolean.token && call.owner.token <= trace::filter.token)
            return trace_.invoke(call, receiver, first, second, third, strings);
        const auto op = static_cast<Op>(call.id);
        if (op == Op::Create) {
            if (entries_.size() >= 4096) throw StorageError{7, "diagnostic record limit"};
            Entry entry{};
            entry.owner = call.owner;
            const auto input_type = call.signature.parameters.front();
            if (input_type == meter_options || input_type == source_options) {
                if (!first) throw ProcessError{"System.ArgumentNullException", nullptr, u"options"};
                if (first > entries_.size() || entries_[first - 1].owner != input_type)
                    throw StorageError{3, "invalid diagnostic options handle"};
                const auto& options = entries_[first - 1];
                entry.name = options.name;
                entry.version = options.version;
                entry.schema = options.schema;
            } else {
                if (!first && call.owner != activity && call.owner != listener)
                    throw ProcessError{"System.ArgumentNullException", nullptr,
                                       call.owner == meter_options ? u"value" : u"name"};
                entry.name = !first && call.owner == activity ? strings.create(u"") : first;
                entry.display = entry.name;
                if (call.signature.parameters.size() == 2) entry.version = second;
                else if (call.owner == source_options || call.owner == activity_source)
                    entry.version = strings.create(u"");
            }
            entries_.push_back(std::move(entry));
            return static_cast<uint32_t>(entries_.size());
        }
        if (!receiver) throw StorageError{6, "System.NullReferenceException"};
        if (receiver > entries_.size() || (entries_[receiver - 1].owner != call.owner &&
            !accepts(call.owner, entries_[receiver - 1].owner)))
            throw StorageError{3, "invalid diagnostic record"};
        auto& entry = entries_[receiver - 1];
        switch (op) {
        // No subscriptions or non-null MeterOptions.Scope can be installed in
        // this subset. Dispose leaves the public name/version snapshot intact.
        case Op::NoSubscribers:
        case Op::NoScope:
        case Op::Dispose:
        case Op::ForwardActivity: return 0;
        case Op::Stop: return 0; // Only unstarted activities are constructible.
        case Op::Source:
            if (!default_source_) {
                if (entries_.size() >= 4096) throw StorageError{7, "diagnostic record limit"};
                Entry item{};
                item.owner = activity_source;
                item.name = item.version = strings.create(u"");
                entries_.push_back(std::move(item));
                default_source_ = static_cast<uint32_t>(entries_.size());
            }
            return default_source_;
        case Op::SetStartTime:
            if ((input >> 62) == 1) entry.start = input;
            return receiver;
        case Op::SetEndTime:
            if ((input >> 62) == 1) {
                const auto begin = entry.start & date_tick_mask;
                const auto end = input & date_tick_mask;
                entry.duration = end > begin ? end - begin : 1;
            }
            return receiver;
        case Op::StartTime: return entry.start;
        case Op::Duration: return entry.duration;
        case Op::SetParent:
            if (!entry.parent && first && !strings.text(first).empty()) entry.parent = first;
            return receiver;
        case Op::ParentId: return entry.parent;
        case Op::RootId: {
            if (!entry.parent || entry.root) return entry.root;
            const auto& id = strings.text(entry.parent);
            if (entry.format == 2) {
                // The W3C trace-id field starts after the two-digit version and dash.
                if (id.size() < 3) throw ProcessError{"System.ArgumentOutOfRangeException",
                    u"startIndex cannot be larger than length of string.", u"startIndex"};
                if (id.size() < 35) throw ProcessError{"System.ArgumentOutOfRangeException",
                    u"Index and length must refer to a location within the string.", u"length"};
                entry.root = strings.substring(entry.parent, 3, 32);
            } else {
                const int32_t start = id.front() == u'|' ? 1 : 0;
                const auto dot = id.find(u'.');
                const auto end = static_cast<int32_t>(dot == id.npos ? id.size() : dot);
                entry.root = strings.substring(entry.parent, start, end - start);
            }
            return entry.root;
        }
        case Op::Name: return entry.name;
        case Op::Rename:
        case Op::SetDisplay:
            if (!first) throw ProcessError{"System.ArgumentNullException", nullptr, u"value"};
            if (op == Op::Rename) entry.name = first;
            else entry.display = first;
            return 0;
        case Op::Version: return entry.version;
        case Op::ChangeVersion: entry.version = first; return 0;
        case Op::Schema: return entry.schema;
        case Op::ChangeSchema: entry.schema = first; return 0;
        case Op::Display: return entry.display;
        case Op::Status: return entry.status;
        case Op::Description: return entry.description;
        case Op::SetStatus:
            entry.status = first;
            entry.description = first == 2 ? second : 0;
            return receiver;
        case Op::SetAllData: entry.all_data = first & 0xffu; return 0;
        case Op::AllData: return entry.all_data;
        case Op::SetFlags: entry.flags = first & 0x7fu; return 0;
        case Op::Flags: return entry.flags;
        case Op::Recorded: return entry.flags & 1u;
        case Op::SetState: entry.state = first; return 0;
        case Op::State: return entry.state;
        case Op::ChangeFormat: entry.format = first & 3u; return receiver;
        case Op::IdFormat: return entry.format;
        case Op::Kind:
        case Op::NotStarted:
        case Op::NoParent:
        case Op::NoId: return 0;
        case Op::GetBaggage:
        case Op::SetBaggage:
        case Op::AddBaggage: {
            // Most recent add wins. Set or remove only the first matching item.
            auto& values = entry.baggage;
            if (op != Op::AddBaggage) {
                for (auto it = values.end(); it != values.begin();) {
                    --it;
                    if (!strings.equal(it->first, first)) continue;
                    if (op == Op::GetBaggage) return it->second;
                    if (second) it->second = second;
                    else {
                        values.erase(it);
                        --item_count_;
                    }
                    return receiver;
                }
                if (op == Op::GetBaggage) return 0;
                if (!second) return receiver;
            }
            if (item_count_ >= 4096) throw StorageError{7, "diagnostic baggage limit"};
            values.emplace_back(first, second);
            ++item_count_;
            return receiver;
        }
        default: throw StorageError{3, "invalid diagnostic operation"};
        }
    }
};

}  // namespace novaclr::vm::typed::diagnostics

#endif
