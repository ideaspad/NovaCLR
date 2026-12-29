#ifndef NOVACLR_VM_TYPED_PROCESS_START_H
#define NOVACLR_VM_TYPED_PROCESS_START_H

#include "vm/typed/activity_tags.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/diagnostics.h"
#include "vm/typed/strings.h"

#include <array>
#include <iterator>

namespace novaclr::vm::typed::process_start {

// Invocation-local data only. No process, environment or native handle access.
inline constexpr auto assembly =
    "System.Diagnostics.Process, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

inline bool is_info(const Module& module, uint32_t row) {
    return assembly_type_ref(module, row, "ProcessStartInfo", "System.Diagnostics", assembly);
}

inline bool is_process(const Module& module, uint32_t row) {
    return assembly_type_ref(module, row, "Process", "System.Diagnostics", assembly);
}

// The token distinguishes the two invocation-local reference types. Only a
// detached Process can be created. There is no way to acquire a system handle.
inline constexpr Type detached_process{Kind::ProcessStartInfo, 1};

enum class Action : uint32_t {
    Create, GetInfo, SetInfo, GetEvents, SetEvents, Close, Refresh, RequireAssociation,
    BeginOutput, BeginError, CancelRead
};

inline bool bind_process(const BindingRequest& request, Call& result) {
    auto shape = request.shape;
    const auto name = request.name;
    const auto bind = [&](Action op, Type returned, std::initializer_list<Type> parameters = {}) {
        result = {{returned, parameters, true}, detached_process, request.token,
                  Builtin::ProcessStart, static_cast<uint32_t>(op)};
        return true;
    };
    constexpr Type integer{Kind::I32}, info{Kind::ProcessStartInfo};
    if (name == "get_StartInfo" || name == "set_StartInfo") {
        const bool setter = name == "set_StartInfo";
        uint32_t token = 0;
        if (!(setter ? shape.take({0x20, 1, 1, 0x12}) : shape.take({0x20, 0, 0x12})) ||
            !shape.type_ref(token) || !shape.end() || !is_info(request.module, token & 0xffffff)) return false;
        return setter ? bind(Action::SetInfo, {}, {info}) : bind(Action::GetInfo, info);
    }
    if (name == "get_EnableRaisingEvents" && shape.end({0x20, 0, 2})) return bind(Action::GetEvents, integer);
    if (name == "set_EnableRaisingEvents" && shape.end({0x20, 1, 1, 2})) return bind(Action::SetEvents, {}, {integer});
    if (shape.end({0x20, 0, 1})) {
        if (name == ".ctor") return bind(Action::Create, {});
        if (name == "Close") return bind(Action::Close, {});
        if (name == "Refresh") return bind(Action::Refresh, {});
        if (name == "WaitForExit") return bind(Action::RequireAssociation, {});
        if (name == "BeginOutputReadLine") return bind(Action::BeginOutput, {});
        if (name == "BeginErrorReadLine") return bind(Action::BeginError, {});
        if (name == "CancelOutputRead" || name == "CancelErrorRead") return bind(Action::CancelRead, {});
        return false;
    }
    if ((name == "WaitForExit" || name == "WaitForInputIdle") && shape.end({0x20, 1, 2, 8})) {
        return bind(Action::RequireAssociation, integer, {integer});
    }
    enum class Result { Int32, Int64, IntPtr, Boolean, String, DateTime, TimeSpan, ProcessPriorityClass };
    struct Query { std::string_view name; Result type; };
    static constexpr Query queries[] = {
        {"get_BasePriority", Result::Int32},
        {"get_ExitCode", Result::Int32},
        {"get_Id", Result::Int32},
        {"get_NonpagedSystemMemorySize", Result::Int32},
        {"get_PagedMemorySize", Result::Int32},
        {"get_PagedSystemMemorySize", Result::Int32},
        {"get_PeakPagedMemorySize", Result::Int32},
        {"get_PeakVirtualMemorySize", Result::Int32},
        {"get_PeakWorkingSet", Result::Int32},
        {"get_PrivateMemorySize", Result::Int32},
        {"get_SessionId", Result::Int32},
        {"get_HandleCount", Result::Int32},
        {"get_VirtualMemorySize", Result::Int32},
        {"get_WorkingSet", Result::Int32},
        {"get_NonpagedSystemMemorySize64", Result::Int64},
        {"get_PagedMemorySize64", Result::Int64},
        {"get_PagedSystemMemorySize64", Result::Int64},
        {"get_PeakPagedMemorySize64", Result::Int64},
        {"get_PeakVirtualMemorySize64", Result::Int64},
        {"get_PeakWorkingSet64", Result::Int64},
        {"get_PrivateMemorySize64", Result::Int64},
        {"get_VirtualMemorySize64", Result::Int64},
        {"get_WorkingSet64", Result::Int64},
        {"get_Handle", Result::IntPtr},
        {"get_MaxWorkingSet", Result::IntPtr},
        {"get_MinWorkingSet", Result::IntPtr},
        {"get_MainWindowHandle", Result::IntPtr},
        {"get_HasExited", Result::Boolean},
        {"get_PriorityBoostEnabled", Result::Boolean},
        {"get_Responding", Result::Boolean},
        {"get_MachineName", Result::String},
        {"get_ProcessName", Result::String},
        {"get_MainWindowTitle", Result::String},
        {"get_StartTime", Result::DateTime},
        {"get_ExitTime", Result::DateTime},
        {"get_PrivilegedProcessorTime", Result::TimeSpan},
        {"get_TotalProcessorTime", Result::TimeSpan},
        {"get_UserProcessorTime", Result::TimeSpan},
        {"get_PriorityClass", Result::ProcessPriorityClass},
        {"WaitForInputIdle", Result::Boolean},
        {"CloseMainWindow", Result::Boolean},
    };
    if (!shape.take({0x20, 0})) return false;
    for (const auto& query : queries) {
        if (name != query.name) continue;
        Type type = integer;
        switch (query.type) {
        case Result::Int32:
            if (!shape.end({8})) return false;
            break;
        case Result::Int64:
            if (!shape.end({10})) return false;
            type = {Kind::I64};
            break;
        case Result::IntPtr:
            if (!shape.end({0x18})) return false;
            type = {sizeof(void*) == 8 ? Kind::I64 : Kind::I32};
            break;
        case Result::Boolean:
            if (!shape.end({2})) return false;
            break;
        case Result::String:
            if (!shape.end({0x0e})) return false;
            type = {Kind::String};
            break;
        case Result::DateTime:
        case Result::TimeSpan:
            if (!shape.take({0x11}) || !shape.runtime(query.type == Result::DateTime ? "DateTime" : "TimeSpan") ||
                !shape.end()) return false;
            type = {query.type == Result::DateTime ? Kind::DateTime : Kind::TimeSpan};
            break;
        case Result::ProcessPriorityClass: {
            uint32_t token = 0;
            if (!shape.take({0x11}) || !shape.type_ref(token) || !shape.end() ||
                !assembly_type_ref(request.module, token & 0xffffff, "ProcessPriorityClass",
                                   "System.Diagnostics", assembly)) return false;
            break;
        }
        }
        return bind(Action::RequireAssociation, type);
    }
    return false;
}

enum class Format { Text, Flag, Handle, Codec, Style, NullableText };
struct Property {
    std::string_view name;
    Format format;
};

inline constexpr Property fields[] = {
    {"FileName", Format::Text},
    {"Arguments", Format::Text},
    {"WorkingDirectory", Format::Text},
    {"UserName", Format::Text},
    {"Verb", Format::Text},
    {"UseShellExecute", Format::Flag},
    {"RedirectStandardInput", Format::Flag},
    {"RedirectStandardOutput", Format::Flag},
    {"RedirectStandardError", Format::Flag},
    {"CreateNoWindow", Format::Flag},
    {"ErrorDialog", Format::Flag},
    {"ErrorDialogParentHandle", Format::Handle},
    {"StandardInputEncoding", Format::Codec},
    {"StandardOutputEncoding", Format::Codec},
    {"StandardErrorEncoding", Format::Codec},
    {"WindowStyle", Format::Style},
#if defined(_WIN32)
    {"Domain", Format::Text},
    {"PasswordInClearText", Format::NullableText},
    {"CreateNewProcessGroup", Format::Flag},
    {"LoadUserProfile", Format::Flag},
    {"UseCredentialsForNetworkingOnly", Format::Flag},
#endif
};

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.forwarding_exception || request.int_comparer ||
        (request.parent & 7u) != 1) return false;
    if (activity_tags::bind(request, result)) return true;
    if (is_process(request.module, request.parent >> 3)) return bind_process(request, result);
    const auto projected = diagnostics::owner(request.module, request.parent >> 3);
    if (projected.kind != Kind::Void) return diagnostics::bind(request, projected, result);
    if (!is_info(request.module, request.parent >> 3)) return false;
    constexpr Type owner{Kind::ProcessStartInfo}, text{Kind::String};
    auto shape = request.shape;
    if (request.name == ".ctor") {
        Signature signature{{}, {}, true};
        if (shape.end({0x20, 1, 1, 0x0e})) signature.parameters = {text};
        else if (shape.end({0x20, 2, 1, 0x0e, 0x0e})) signature.parameters = {text, text};
        else if (!shape.end({0x20, 0, 1})) return false;
        result = {signature, owner, request.token, Builtin::ProcessStart, 0};
        return true;
    }

    const bool setter = request.name.substr(0, 4) == "set_";
    if (!setter && request.name.substr(0, 4) != "get_") return false;
    if (setter ? !shape.take({0x20, 1, 1}) : !shape.take({0x20, 0})) return false;
    for (uint32_t i = 0; i < std::size(fields); ++i) {
        if (request.name.substr(4) != fields[i].name) continue;
        Type type = text;
        switch (fields[i].format) {
        case Format::Text:
        case Format::NullableText:
            if (!shape.end({0x0e})) return false;
            break;
        case Format::Flag:
            if (!shape.end({0x02})) return false;
            type = {Kind::I32};
            break;
        case Format::Handle:
            if (!shape.end({0x18})) return false;
            type = {sizeof(void*) == 8 ? Kind::I64 : Kind::I32};
            break;
        case Format::Codec:
            if (!shape.take({0x12}) || !shape.runtime("Encoding", "System.Text") || !shape.end()) return false;
            type = {Kind::Encoding};
            break;
        case Format::Style: {
            uint32_t token = 0;
            if (!shape.take({0x11}) || !shape.type_ref(token) || !shape.end() ||
                !assembly_type_ref(request.module, token & 0xffffffu, "ProcessWindowStyle",
                                   "System.Diagnostics", assembly)) return false;
            type = {Kind::I32};
            break;
        }
        }
        const auto signature = setter ? Signature{{}, {type}, true} : Signature{type, {}, true};
        result = {signature, owner, request.token, Builtin::ProcessStart, i + 1};
        return true;
    }
    return false;
}

class Records {
public:
    uint32_t process(uint32_t id, uint32_t operation, uint32_t input) {
        const auto action = static_cast<Action>(operation);
        if (action == Action::Create) {
            if (detached_.size() >= 4096) throw StorageError{7, "detached process budget exhausted"};
            detached_.push_back({});
            return static_cast<uint32_t>(detached_.size());
        }
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (id > detached_.size()) throw StorageError{3, "invalid detached process slot"};
        auto& state = detached_[id - 1];
        switch (action) {
        case Action::GetInfo:
            if (!state.info) state.info = create(0, 0);
            return state.info;
        case Action::SetInfo:
            if (!input) throw ProcessError{"System.ArgumentNullException", nullptr, u"value"};
            if (input > records_.size()) throw StorageError{3, "invalid process start info slot"};
            state.info = input;
            return 0;
        case Action::GetEvents:
            return state.events;
        case Action::SetEvents:
            state.events = input & 0xffu;
            return 0;
        case Action::Close:
        case Action::Refresh:
            // No linked process or cache to release. Configuration survives both.
            return 0;
        case Action::RequireAssociation:
            throw ProcessError{"System.InvalidOperationException", u"No process is associated with this object."};
        case Action::BeginOutput:
            throw ProcessError{"System.InvalidOperationException",
                               u"StandardOut has not been redirected or the process hasn't started yet."};
        case Action::BeginError:
            throw ProcessError{"System.InvalidOperationException", u"StandardError has not been redirected."};
        case Action::CancelRead:
            throw ProcessError{"System.InvalidOperationException", u"No async read operation is in progress on the stream."};
        default:
            throw StorageError{3, "invalid detached process operation"};
        }
    }

    uint32_t create(uint32_t file, uint32_t arguments) {
        if (records_.size() >= 4096) throw StorageError{7, "process start info budget exhausted"};
        records_.push_back({file, arguments});
        return static_cast<uint32_t>(records_.size());
    }

    uint64_t access(uint32_t id, uint32_t property, bool write, uint64_t input, StringPool& strings) {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (id > records_.size() || !property || property > std::size(fields)) {
            throw StorageError{3, "invalid process start info slot"};
        }
        auto& value = records_[id - 1][property - 1];
        const auto format = fields[property - 1].format;
        if (write) {
            if (format == Format::Style && input > 3) {
                throw StorageError{6, "System.ComponentModel.InvalidEnumArgumentException"};
            }
            value = format == Format::Flag ? (input & 0xffu) : input;
            return 0;
        }
        return !value && format == Format::Text ? strings.create(u"") : value;
    }

private:
    struct Detached { uint32_t info = 0; uint32_t events = 0; };
    std::vector<Detached> detached_;
    std::vector<std::array<uint64_t, std::size(fields)>> records_;
};

} // namespace novaclr::vm::typed::process_start

#endif
