namespace tar {
inline constexpr auto scope =
    "System.Formats.Tar, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
inline constexpr Type base{Kind::IoRecord, 510}, posix{Kind::IoRecord, 511};
inline constexpr Type reader_type{Kind::IoRecord, 516}, writer_type{Kind::IoRecord, 517};

inline bool entry(Type type) {
    return type.kind == Kind::IoRecord && type.token >= base.token && type.token < reader_type.token;
}
inline bool valid(Type type) { return entry(type) || type == reader_type || type == writer_type; }
inline uint32_t identity(const Module& module, uint32_t row) {
    constexpr const char* names[] = {"TarEntry", "PosixTarEntry", "V7TarEntry", "UstarTarEntry",
                                     "PaxTarEntry", "GnuTarEntry", "TarReader", "TarWriter"};
    for (uint32_t k = 0; k < std::size(names); ++k)
        if (assembly_type_ref(module, row, names[k], "System.Formats.Tar", scope)) return base.token + k;
    return 0;
}

enum class Op : uint32_t {
    New = 0, Format = 6100, EntryType, Checksum, DataOffset, Length, Data, SetData, Name, SetName,
    Link, SetLink, User, SetUser, Group, SetGroup, Uid, SetUid, Gid, SetGid, Mode, SetMode,
    Major, SetMajor, Minor, SetMinor, Modified, SetModified, Access, SetAccess, Change, SetChange,
    Next, Write, Close
};

inline bool bind(const BindingRequest& request, Type owner, Call& result) {
    constexpr Type integer{Kind::I32}, wide{Kind::I64}, str{Kind::String}, date{Kind::DateTimeOffset};
    auto shape = request.shape;
    const auto n = request.name;
    const auto emit = [&](Op op, Type out = {}, std::vector<Type> args = {}, uint32_t tag = 0) {
        if (!shape.end()) return false;
        result = {{out, args, true}, owner, request.token, Builtin::IoRecord, tag | static_cast<uint32_t>(op)};
        return true;
    };
    const auto type = [&](std::string_view name) {
        uint32_t token;
        return shape.type_ref(token) &&
               assembly_type_ref(request.module, token & 0xffffffu, name, "System.Formats.Tar", scope);
    };
    if (n == "get_Format" && (owner == base || owner == writer_type))
        return shape.take({32, 0, 17}) && type("TarEntryFormat") && emit(Op::Format, integer);
    if (!entry(owner)) {
        if (n == "Dispose") return shape.take({32, 0, 1}) && emit(Op::Close);
        if (n == "DisposeAsync")
            return shape.take({32, 0}) && completion::result_type(shape, completion::value_task) &&
                   emit(Op::Close, completion::value_task, {}, completion::tag);
        if (n == ".ctor") {
            if (shape.take({32, 2, 1, 18}))
                return shape.runtime("Stream", "System.IO") && shape.take({2}) &&
                       emit(Op::New, {}, {stream_type, integer});
            if (owner != writer_type) return false;
            if (shape.take({32, 1, 1, 18}))
                return shape.runtime("Stream", "System.IO") && emit(Op::New, {}, {stream_type});
            return shape.take({32, 3, 1, 18}) && shape.runtime("Stream", "System.IO") && shape.take({17}) &&
                   type("TarEntryFormat") && shape.take({2}) && emit(Op::New, {}, {stream_type, integer, integer});
        }
        if (owner == reader_type)
            return n == "GetNextEntry" && shape.take({32, 1, 18}) && type("TarEntry") &&
                   shape.take({2}) && emit(Op::Next, base, {integer});
        if (n == "WriteEntry")
            return shape.take({32, 1, 1, 18}) && type("TarEntry") && emit(Op::Write, {}, {base});
        return n == "WriteEntryAsync" && shape.take({32, 2}) && completion::result_type(shape, completion::task) &&
               shape.take({18}) && type("TarEntry") && shape.take({17}) &&
               shape.runtime("CancellationToken", "System.Threading") &&
               emit(Op::Write, completion::task, {base, completion::cancel}, completion::tag);
    }
    if (n == ".ctor" && owner.token > posix.token) {
        if (shape.take({32, 1, 1, 18})) return type("TarEntry") && emit(Op::New, {}, {base});
        return shape.take({32, 2, 1, 17}) && type("TarEntryType") && shape.take({14}) &&
               emit(Op::New, {}, {integer, str});
    }
    if (owner == base) {
        if (n == "get_EntryType") return shape.take({32, 0, 17}) && type("TarEntryType") && emit(Op::EntryType, integer);
        if (n == "get_Checksum") return shape.take({32, 0, 8}) && emit(Op::Checksum, integer);
        if (n == "get_DataOffset") return shape.take({32, 0, 10}) && emit(Op::DataOffset, wide);
        if (n == "get_Length") return shape.take({32, 0, 10}) && emit(Op::Length, wide);
    }
    const bool set = n.substr(0, 4) == "set_";
    if (set ? !shape.take({32, 1, 1}) : n.substr(0, 4) != "get_" || !shape.take({32, 0})) return false;
    const auto property = n.substr(4);
    const auto field = [&](Op get, Op put, Type value) {
        return set ? emit(put, {}, {value}) : emit(get, value);
    };
    if (owner == base) {
        if (property == "Name") return shape.take({14}) && field(Op::Name, Op::SetName, str);
        if (property == "LinkName") return shape.take({14}) && field(Op::Link, Op::SetLink, str);
        if (property == "Gid") return shape.take({8}) && field(Op::Gid, Op::SetGid, integer);
        if (property == "Uid") return shape.take({8}) && field(Op::Uid, Op::SetUid, integer);
        if (property == "Mode")
            return shape.take({17}) && shape.runtime("UnixFileMode", "System.IO") && field(Op::Mode, Op::SetMode, integer);
        if (property == "DataStream")
            return shape.take({18}) && shape.runtime("Stream", "System.IO") && field(Op::Data, Op::SetData, stream_type);
    }
    if (owner == posix) {
        if (property == "UserName") return shape.take({14}) && field(Op::User, Op::SetUser, str);
        if (property == "GroupName") return shape.take({14}) && field(Op::Group, Op::SetGroup, str);
        if (property == "DeviceMajor") return shape.take({8}) && field(Op::Major, Op::SetMajor, integer);
        if (property == "DeviceMinor") return shape.take({8}) && field(Op::Minor, Op::SetMinor, integer);
    }
    if (!shape.take({17}) || !shape.runtime("DateTimeOffset")) return false;
    if (owner == base && property == "ModificationTime") return field(Op::Modified, Op::SetModified, date);
    if (owner.token != 515) return false;
    if (property == "AccessTime") return field(Op::Access, Op::SetAccess, date);
    return property == "ChangeTime" && field(Op::Change, Op::SetChange, date);
}
} // namespace tar
