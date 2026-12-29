// Included in uri_value.cpp. These descriptors never open paths, sockets or streams.
namespace network_data {
using namespace network_option;
namespace scope = exception_catalog::Scope;

constexpr uint32_t base = ip_operation_flag | option_operation_flag | 0x300u;
constexpr bool handles(uint32_t id) { return (id & ~0xffu) == base; }

enum class Action : uint32_t {
    NewPacket, PacketBuffer, PacketCount, PacketEnd, PacketFile, PacketOffset, PacketOffsetLong,
    Attach, Adjust, AttachMemory, EventBuffer, EventView,
    NewReceive, Count, MessageType, EndOfMessage, Description,
    NewCache, CacheLevel,
    EnumRead = 0x80, EnumWrite = 0xc0
};

constexpr Type octets{Kind::ByteArray}, byte_memory{Kind::ByteMemory}, read_memory{Kind::ReadOnlyByteMemory};
constexpr auto sockets = "System.Net.Sockets, Version=10.0.0.0, Culture=neutral, "
                         "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

struct EnumProperty {
    uint32_t owner;
    View name, type, ns, assembly;
    bool read_only = false;
};

constexpr EnumProperty enums[] = {
    {SocketEvent, "SocketFlags", "SocketFlags", "System.Net.Sockets", sockets},
    {SocketEvent, "SocketError", "SocketError", "System.Net.Sockets", scope::NetPrimitives},
    {SocketEvent, "SendPacketsFlags", "TransmitFileOptions", "System.Net.Sockets", sockets},
    {SocketEvent, "LastOperation", "SocketAsyncOperation", "System.Net.Sockets", sockets, true},
    {MailDraft, "Priority", "MailPriority", "System.Net.Mail", scope::NetMail},
    {MailDraft, "DeliveryNotificationOptions", "DeliveryNotificationOptions", "System.Net.Mail", scope::NetMail},
    {MailDraft, "BodyTransferEncoding", "TransferEncoding", "System.Net.Mime", scope::NetMail}
};
static_assert(std::size(enums) <= 0x40);

bool bind(const BindingRequest& request, Call& result, uint32_t owner) {
    auto shape = request.shape;
    const auto name = request.name;
    const Type record{Kind::IoRecord, owner};
    const auto emit = [&](Action action, Type output, std::initializer_list<Type> input = {}, bool instance = true) {
        result = {{output, input, instance}, instance ? record : Type{}, request.token,
                  name == ".ctor" ? Builtin::IPAddressCtor : Builtin::Uri, base | static_cast<uint32_t>(action)};
        return true;
    };
    const auto check_ref = [&](View type, View ns, View assembly) {
        uint32_t token = 0;
        return shape.type_ref(token) &&
            assembly_type_ref(request.module, token & 0xffffffu, type, ns, assembly);
    };
    const auto memory = [&](bool writable) {
        return shape.take({0x15, 0x11}) && shape.runtime(writable ? "Memory`1" : "ReadOnlyMemory`1") &&
            shape.take({1, 5});
    };
    if (owner == PacketElement) {
        if (name == ".ctor") {
            for (const auto kind : {Kind::String, Kind::ByteArray}) {
                const bool path = kind == Kind::String;
                const Type first{kind};
                constexpr uint8_t arities[] = {1, 3, 4};
                for (const auto n : arities) {
                    auto candidate = shape;
                    if (!candidate.take({0x20, n, 1}) ||
                        !(path ? candidate.take({14}) : candidate.take({0x1d, 5}))) continue;
                    if (n == 1) return candidate.end() && emit(Action::NewPacket, {}, {first});
                    const bool wide = path && candidate.take({10});
                    if (!wide && !candidate.take({8})) return false;
                    const Type position = wide ? Type{Kind::I64} : integer;
                    if (n == 3) return candidate.end({8}) && emit(Action::NewPacket, {}, {first, position, integer});
                    return candidate.end({8, 2}) && emit(Action::NewPacket, {}, {first, position, integer, integer});
                }
            }
            if (shape.take({0x20, 1, 1})) return memory(false) && shape.end() &&
                emit(Action::NewPacket, {}, {read_memory});
            return shape.take({0x20, 2, 1}) && memory(false) && shape.end({2}) &&
                emit(Action::NewPacket, {}, {read_memory, integer});
        }
        if (name == "get_Buffer") return shape.end({0x20, 0, 0x1d, 5}) && emit(Action::PacketBuffer, octets);
        if (name == "get_Count") return shape.end({0x20, 0, 8}) && emit(Action::PacketCount, integer);
        if (name == "get_EndOfPacket") return shape.end({0x20, 0, 2}) && emit(Action::PacketEnd, integer);
        if (name == "get_FilePath") return shape.end({0x20, 0, 14}) && emit(Action::PacketFile, text);
        if (name == "get_Offset") return shape.end({0x20, 0, 8}) && emit(Action::PacketOffset, integer);
        return name == "get_OffsetLong" && shape.end({0x20, 0, 10}) &&
            emit(Action::PacketOffsetLong, {Kind::I64});
    }
    if (owner == SocketEvent) {
        if (name == "SetBuffer") {
            if (shape.end({0x20, 3, 1, 0x1d, 5, 8, 8})) return emit(Action::Attach, {}, {octets, integer, integer});
            if (shape.end({0x20, 2, 1, 8, 8})) return emit(Action::Adjust, {}, {integer, integer});
            return shape.take({0x20, 1, 1}) && memory(true) && shape.end() &&
                emit(Action::AttachMemory, {}, {byte_memory});
        }
        if (name == "get_Buffer") return shape.end({0x20, 0, 0x1d, 5}) && emit(Action::EventBuffer, octets);
        if (name == "get_MemoryBuffer") return shape.take({0x20, 0}) && memory(true) && shape.end() &&
            emit(Action::EventView, byte_memory);
    }
    if (owner == SocketEvent || owner == MailDraft) {
        const bool write = name.substr(0, 4) == "set_";
        if (!write && name.substr(0, 4) != "get_") return false;
        for (uint32_t i = 0; i < std::size(enums); ++i) {
            const auto& item = enums[i];
            if (owner != item.owner || name.substr(4) != item.name) continue;
            if (write ? item.read_only || !shape.take({0x20, 1, 1, 0x11}) : !shape.take({0x20, 0, 0x11}))
                return false;
            if (!check_ref(item.type, item.ns, item.assembly) || !shape.end()) return false;
            const auto action = static_cast<Action>(static_cast<uint32_t>(write ? Action::EnumWrite : Action::EnumRead) + i);
            return write ? emit(action, {}, {integer}) : emit(action, integer);
        }
    }
    if (owner == WebSocketResult) {
        const auto message = [&] { return check_ref("WebSocketMessageType", "System.Net.WebSockets", scope::WebSockets); };
        if (name == ".ctor") return shape.take({0x20, 3, 1, 8, 0x11}) && message() && shape.end({2}) &&
            emit(Action::NewReceive, {}, {integer, integer, integer});
        if (name == "get_Count") return shape.end({0x20, 0, 8}) && emit(Action::Count, integer);
        if (name == "get_MessageType") return shape.take({0x20, 0, 0x11}) && message() && shape.end() &&
            emit(Action::MessageType, integer);
        if (name == "get_EndOfMessage") return shape.end({0x20, 0, 2}) && emit(Action::EndOfMessage, integer);
        return name == "get_CloseStatusDescription" && shape.end({0x20, 0, 14}) && emit(Action::Description, text);
    }
    if (owner == CacheSettings) {
        const auto level = [&] { return check_ref("RequestCacheLevel", "System.Net.Cache", scope::NetPrimitives); };
        if (name == ".ctor") {
            if (shape.end({0x20, 0, 1})) return emit(Action::NewCache, {});
            return shape.take({0x20, 1, 1, 0x11}) && level() && shape.end() && emit(Action::NewCache, {}, {integer});
        }
        return name == "get_Level" && shape.take({0x20, 0, 0x11}) && level() && shape.end() &&
            emit(Action::CacheLevel, integer);
    }
    return false;
}

void check_slice(uint32_t length, uint32_t start, uint32_t count) {
    if (start > length) throw UriFailure{"System.ArgumentOutOfRangeException", u"offset"};
    if (count > length - start) throw UriFailure{"System.ArgumentOutOfRangeException", u"count"};
}

template<class Records>
Number invoke(const Call& call, uint32_t receiver, UriValues::Arguments& args,
              Bytes& bytes, uint32_t offset, uint32_t count, Records& records) {
    const auto code = call.id & 0xffu;
    const auto action = static_cast<Action>(code);
    const auto& params = call.signature.parameters;
    const auto a = static_cast<uint32_t>(args[0].bits), b = static_cast<uint32_t>(args[1].bits);
    const auto c = static_cast<uint32_t>(args[2].bits);
    const auto number = [](uint32_t n) { return Number{Kind::I32, n}; };
    const auto memory = [&](uint32_t id, uint32_t start, uint32_t length) {
        check_slice(id ? bytes.size(id) : 0, start, length);
        args[0] = number(start);
        args[1] = number(length);
        return Number{Kind::ByteMemory, id};
    };
    if (call.builtin == Builtin::IPAddressCtor) {
        if (records.size() >= 8192) throw StorageError{7, "network option storage limit"};
        const auto owner = call.owner.token;
        typename Records::value_type entry{owner, 0, 0, 0};
        auto& values = entry.values;
        if (action == Action::NewPacket) {
            const auto kind = params[0].kind;
            if (kind == Kind::ReadOnlyByteMemory) {
                check_slice(a ? bytes.size(a) : 0, offset, count);
                // Memory-backed descriptors do not expose the original byte array.
                values[4] = count;
                values[5] = b;
                values[6] = a;
                values[7] = offset;
            } else {
                const bool path = kind == Kind::String;
                if (!a) throw UriFailure{"System.ArgumentNullException", path ? u"filepath" : u"buffer"};
                const uint64_t position = args[1].bits;
                const auto length = params.size() == 1 && !path ? bytes.size(a) : c;
                if (path) {
                    const auto limit = params.size() > 1 && params[1].kind == Kind::I64 ?
                        uint64_t{INT64_MAX} : uint64_t{INT32_MAX};
                    if (position > limit)
                        throw UriFailure{"System.ArgumentOutOfRangeException", u"offset"};
                    if (length > INT32_MAX) throw UriFailure{"System.ArgumentOutOfRangeException", u"count"};
                } else check_slice(bytes.size(a), b, length);
                values[path ? 1 : 0] = a;
                values[2] = b;
                values[3] = static_cast<uint32_t>(position >> 32);
                values[4] = length;
                values[5] = static_cast<uint32_t>(args[3].bits);
            }
        } else if (action == Action::NewReceive) {
            if (a > INT32_MAX) throw UriFailure{"System.ArgumentOutOfRangeException", u"count"};
            values[0] = a;
            values[1] = b;
            values[2] = c;
        } else if (action == Action::NewCache) {
            if (a > 6) throw UriFailure{"System.ArgumentOutOfRangeException", u"level"};
            values[0] = a;
        } else throw StorageError{3, "invalid network descriptor constructor"};
        records.push_back(entry);
        return {Kind::IoRecord, records.size()};
    }
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    if (receiver > records.size() || records[receiver - 1].owner != call.owner.token)
        throw StorageError{3, "invalid network descriptor"};
    auto& item = records[receiver - 1];
    auto& values = item.values;
    if (code >= static_cast<uint32_t>(Action::EnumRead)) {
        const bool write = code >= static_cast<uint32_t>(Action::EnumWrite);
        const auto index = code & 0x3fu;
        if (index >= std::size(enums) || enums[index].owner != item.owner || (write && enums[index].read_only))
            throw StorageError{3, "invalid network enum"};
        const auto name = enums[index].name;
        if (name == "LastOperation") return number(0); // no operation has started
        auto& cell = name == "SendPacketsFlags" ? item.local :
            item.owner == SocketEvent ? values[name == "SocketFlags" ? 9 : 10] :
            values[name == "Priority" ? 2 : name == "DeliveryNotificationOptions" ? 3 : 4];
        if (!write) return number(name == "Priority" && cell == UINT32_MAX ? 0u : cell);
        if (name == "DeliveryNotificationOptions" && a > 7 && a != 0x08000000u)
            throw UriFailure{"System.ArgumentOutOfRangeException", u"value"};
        cell = a;
        return {};
    }
    switch (action) {
        case Action::PacketBuffer: return {Kind::ByteArray, values[0]};
        case Action::PacketFile: return {Kind::String, values[1]};
        case Action::PacketCount: return number(values[4]);
        case Action::PacketEnd: return number(values[5]);
        case Action::PacketOffset:
            if (values[3] || values[2] > INT32_MAX) throw StorageError{6, "System.OverflowException"};
            return number(values[2]);
        case Action::PacketOffsetLong: return {Kind::I64, (uint64_t{values[3]} << 32) | values[2]};
        case Action::Attach:
        case Action::AttachMemory: {
            const bool array = action == Action::Attach;
            const auto capacity = a ? bytes.size(a) : 0;
            if (a) check_slice(capacity, array ? b : offset, array ? c : count);
            // Keep the selected range distinct from the underlying Memory<byte> view.
            values[1] = !a ? 0 : array ? c : count;
            values[2] = a && array ? b : 0;
            values[5] = array ? a : 0;
            values[6] = a;
            values[7] = array ? 0 : offset;
            values[8] = array ? capacity : count;
            return {};
        }
        case Action::Adjust:
            if (!values[6]) return {};
            if (!values[5]) throw StorageError{6, "System.InvalidOperationException"};
            check_slice(values[8], a, b);
            values[1] = b;
            values[2] = a;
            return {};
        case Action::EventBuffer: return {Kind::ByteArray, values[5]};
        case Action::EventView: return memory(values[6], values[7], values[8]);
        case Action::Count: return number(values[0]);
        case Action::MessageType: return number(values[1]);
        case Action::EndOfMessage: return number(values[2]);
        case Action::Description: return {Kind::String, 0};
        case Action::CacheLevel: return number(values[0]);
        default: throw StorageError{3, "unknown network descriptor operation"};
    }
}

}  // namespace network_data
