inline constexpr Type zip_archive{Kind::IoRecord, 18};
inline constexpr Type zip_entry{Kind::IoRecord, 19};

enum class ZipOp : uint32_t {
    New = 0, Mode = 5100, Comment, SetComment, Close, Get, Create, Open, Delete,
    Name, FullName, Archive, Length, CompressedLength, Crc, Encrypted, Attributes, SetAttributes
};

inline bool bind_archive(const BindingRequest& request, Type owner, Call& result) {
    using Op = ZipOp;
    constexpr Type text{Kind::String}, integer{Kind::I32}, wide{Kind::I64};
    auto shape = request.shape;
    const auto n = request.name;
    const auto bind = [&](Op op, Type out = {}, std::vector<Type> args = {}) {
        result = {{out, args, true}, owner, request.token, Builtin::IoRecord, static_cast<uint32_t>(op)};
        return true;
    };
    const auto type = [&](std::string_view name) {
        uint32_t token;
        return shape.type_ref(token) &&
               assembly_type_ref(request.module, token & 0xffffffu, name, "System.IO.Compression", compression);
    };
    if (n == "get_Comment") return shape.end({32, 0, 14}) && bind(Op::Comment, text);
    if (n == "set_Comment") return shape.end({32, 1, 1, 14}) && bind(Op::SetComment, {}, {text});
    if (owner == zip_archive) {
        if (n == ".ctor") {
            uint8_t count = 1;
            while (count <= 4 && !shape.take({32, count, 1, 18})) ++count;
            if (count > 4 || !shape.runtime("Stream", "System.IO")) return false;
            std::vector<Type> args{stream_type};
            if (count >= 2) {
                if (!shape.take({17}) || !type("ZipArchiveMode")) return false;
                args.push_back(integer);
            }
            if (count >= 3) {
                if (!shape.take({2})) return false;
                args.push_back(integer);
            }
            if (count == 4) {
                if (!shape.take({18}) || !shape.runtime("Encoding", "System.Text")) return false;
                args.push_back({Kind::Encoding});
            }
            return shape.end() && bind(Op::New, {}, args);
        }
        if (n == "Dispose") return shape.end({32, 0, 1}) && bind(Op::Close);
        if (n == "get_Mode")
            return shape.take({32, 0, 17}) && type("ZipArchiveMode") && shape.end() && bind(Op::Mode, integer);
        if (n == "CreateEntry" || n == "GetEntry") {
            const bool level = n == "CreateEntry" && shape.take({32, 2, 18});
            if ((!level && !shape.take({32, 1, 18})) || !type("ZipArchiveEntry") || !shape.take({14})) return false;
            if (level) return shape.take({17}) && type("CompressionLevel") && shape.end() &&
                              bind(Op::Create, zip_entry, {text, integer});
            return shape.end() && bind(n == "GetEntry" ? Op::Get : Op::Create, zip_entry, {text});
        }
        return false;
    }
    if (n == "get_Name") return shape.end({32, 0, 14}) && bind(Op::Name, text);
    if (n == "get_FullName" || n == "ToString") return shape.end({32, 0, 14}) && bind(Op::FullName, text);
    if (n == "get_Archive")
        return shape.take({32, 0, 18}) && type("ZipArchive") && shape.end() && bind(Op::Archive, zip_archive);
    if (n == "get_Length") return shape.end({32, 0, 10}) && bind(Op::Length, wide);
    if (n == "get_CompressedLength") return shape.end({32, 0, 10}) && bind(Op::CompressedLength, wide);
    if (n == "get_Crc32") return shape.end({32, 0, 9}) && bind(Op::Crc, integer);
    if (n == "get_ExternalAttributes") return shape.end({32, 0, 8}) && bind(Op::Attributes, integer);
    if (n == "set_ExternalAttributes") return shape.end({32, 1, 1, 8}) && bind(Op::SetAttributes, {}, {integer});
    if (n == "get_IsEncrypted") return shape.end({32, 0, 2}) && bind(Op::Encrypted, integer);
    if (n == "Delete") return shape.end({32, 0, 1}) && bind(Op::Delete);
    return n == "Open" && shape.take({32, 0, 18}) && shape.runtime("Stream", "System.IO") && shape.end() &&
           bind(Op::Open, stream_type);
}
