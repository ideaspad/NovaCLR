// In-memory resources use the existing local-only I/O records. The IDs are
// distinct from streams and do not expose file paths or deserialization.
namespace resources {
inline constexpr Type writer{Kind::IoRecord, 0x7201};
inline constexpr Type reader{Kind::IoRecord, 0x7202};
inline constexpr Type set{Kind::IoRecord, 0x7203};
inline constexpr Type iwriter{Kind::IoRecord, 0x7204};
inline constexpr Type ireader{Kind::IoRecord, 0x7205};
inline constexpr Type manager{Kind::IoRecord, 0x7206};
inline constexpr auto writer_identity =
    "System.Resources.Writer, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

inline bool valid(Type type) {
    return type.kind == Kind::IoRecord && type.token >= writer.token && type.token <= manager.token;
}

inline bool assignable(Type expected, Type actual) {
    return actual.kind == Kind::Null || (expected == iwriter && actual == writer) ||
           (expected == ireader && actual == reader);
}

inline uint32_t identity(const Module& module, uint32_t row) {
    constexpr auto ns = "System.Resources";
    if (runtime_type(module, row, "ResourceManager", ns)) return manager.token;
    if (runtime_type(module, row, "ResourceReader", ns)) return reader.token;
    if (runtime_type(module, row, "ResourceSet", ns)) return set.token;
    if (runtime_type(module, row, "IResourceReader", ns)) return ireader.token;
    if (assembly_type_ref(module, row, "ResourceWriter", ns, writer_identity)) return writer.token;
    if (assembly_type_ref(module, row, "IResourceWriter", ns, writer_identity)) return iwriter.token;
    return 0;
}

enum class Op : uint32_t {
    Create = 0, Close = 0x7201, Generate, String, Bytes, Object, Stream, Data, ReadData, GetString, GetObject,
    BaseName, Ignore, SetIgnore, Release, GetSet, ManifestStream
};

inline bool owns(const Call& call) {
    return valid(call.owner) || (call.owner.kind == Kind::AssemblyContext &&
        call.id == static_cast<uint32_t>(Op::ManifestStream));
}

inline bool bind_manifest_stream(const BindingRequest& request, uint32_t row, Call& result) {
    auto shape = request.shape;
    if (!runtime_type(request.module, row, "Assembly", "System.Reflection") ||
        !shape.take({0x20, 1, 0x12}) || !shape.runtime("Stream", "System.IO") || !shape.end({0x0e}))
        return false;
    const Type owner{Kind::AssemblyContext, 0x01000000u | row};
    result = {{stream_type, {{Kind::String}}, true}, owner, request.token, Builtin::IoRecord,
              static_cast<uint32_t>(Op::ManifestStream)};
    return true;
}

inline bool bind(const BindingRequest& request, Type owner, Call& result) {
    const auto name = request.name;
    auto shape = request.shape;
    constexpr Type text{Kind::String}, array{Kind::ByteArray}, obj{Kind::Object}, integer{Kind::I32};
    const auto match = [&](Op op, Type out, std::vector<Type> args = {}) {
        result = {{out, args, true}, owner, request.token, Builtin::IoRecord, static_cast<uint32_t>(op)};
        return true;
    };
    if (owner == manager) {
        if (name == ".ctor") {
            if (shape.take({32, 1, 1, 18}))
                return shape.runtime("Type") && shape.end() && match(Op::Create, {}, {{Kind::RuntimeType}});
            const bool custom = shape.take({32, 3, 1, 14, 18});
            if (!custom && !shape.take({32, 2, 1, 14, 18})) return false;
            uint32_t token = 0;
            if (!shape.runtime("Assembly", "System.Reflection", &token)) return false;
            const Type assembly{Kind::AssemblyContext, token};
            if (!custom) return shape.end() && match(Op::Create, {}, {text, assembly});
            return shape.take({18}) && shape.runtime("Type") && shape.end() &&
                   match(Op::Create, {}, {text, assembly, {Kind::RuntimeType}});
        }
        if (name == "get_BaseName") return shape.end({32, 0, 14}) && match(Op::BaseName, text);
        if (name == "get_IgnoreCase") return shape.end({32, 0, 2}) && match(Op::Ignore, integer);
        if (name == "set_IgnoreCase") return shape.end({32, 1, 1, 2}) && match(Op::SetIgnore, {}, {integer});
        if (name == "ReleaseAllResources") return shape.end({32, 0, 1}) && match(Op::Release, {});
        constexpr Type culture{Kind::InvariantCulture};
        if (name == "GetResourceSet")
            return shape.take({32, 3, 18}) && shape.runtime("ResourceSet", "System.Resources") &&
                   shape.take({18}) && shape.runtime("CultureInfo", "System.Globalization") &&
                   shape.end({2, 2}) && match(Op::GetSet, set, {culture, integer, integer});
        if (name != "GetString" && name != "GetObject") return false;
        const bool is_text = name == "GetString";
        const auto op = is_text ? Op::GetString : Op::GetObject;
        const auto out = is_text ? text : obj;
        const uint8_t type = is_text ? 14 : 28;
        if (shape.end({32, 1, type, 14})) return match(op, out, {text});
        return shape.take({32, 2, type, 14, 18}) && shape.runtime("CultureInfo", "System.Globalization") &&
               shape.end() && match(op, out, {text, culture});
    }
    if (name == ".ctor" && owner != iwriter && owner != ireader) {
        if (!shape.take({32, 1, 1, 18})) return false;
        if (owner == set) {
            auto copy = shape;
            if (copy.runtime("IResourceReader", "System.Resources") && copy.end())
                return match(Op::Create, {}, {ireader});
        }
        return shape.runtime("Stream", "System.IO") && shape.end() && match(Op::Create, {}, {stream_type});
    }
    if (name == "Close" || (name == "Dispose" && owner != iwriter && owner != ireader))
        return shape.end({32, 0, 1}) && match(Op::Close, {});
    if (owner == writer || owner == iwriter) {
        if (name == "Generate") return shape.end({32, 0, 1}) && match(Op::Generate, {});
        if (name == "AddResourceData" && owner == writer)
            return shape.end({32, 3, 1, 14, 14, 29, 5}) && match(Op::Data, {}, {text, text, array});
        if (name != "AddResource") return false;
        if (shape.end({32, 2, 1, 14, 14})) return match(Op::String, {}, {text, text});
        if (shape.end({32, 2, 1, 14, 29, 5})) return match(Op::Bytes, {}, {text, array});
        if (shape.end({32, 2, 1, 14, 28})) return match(Op::Object, {}, {text, obj});
        if (owner != writer) return false;
        if (shape.take({32, 2, 1, 14, 18}))
            return shape.runtime("Stream", "System.IO") && shape.end() &&
                   match(Op::Stream, {}, {text, stream_type});
        return shape.take({32, 3, 1, 14, 18}) && shape.runtime("Stream", "System.IO") &&
               shape.end({2}) && match(Op::Stream, {}, {text, stream_type, integer});
    }
    if (owner == reader && name == "GetResourceData")
        return shape.end({32, 3, 1, 14, 16, 14, 16, 29, 5}) &&
               match(Op::ReadData, {}, {text, {Kind::ReferenceAddress},
                                          {Kind::ReferenceAddress, static_cast<uint32_t>(Kind::ByteArray)}});
    if (owner != set || (name != "GetString" && name != "GetObject")) return false;
    const bool is_text = name == "GetString";
    const auto op = is_text ? Op::GetString : Op::GetObject;
    const auto out = is_text ? text : obj;
    const uint8_t type = is_text ? 14 : 28;
    if (shape.end({32, 1, type, 14})) return match(op, out, {text});
    return shape.end({32, 2, type, 14, 2}) && match(op, out, {text, integer});
}
inline bool field(const Module& module, uint32_t token, Call& result) {
    if (bind_null_reader(module, token, result)) return true;
    const auto row = token & 0xffffffu;
    const auto& meta = module.tables;
    if ((token >> 24) != 10 || !row || row > meta.count(10)) return false;
    const auto parent = meta.get(10, row, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "ResourceManager", "System.Resources"))
        return false;
    const auto name = meta.string(meta.get(10, row, 1));
    if (name != "HeaderVersionNumber" && name != "MagicNumber") return false;
    if (!Shape(module, meta.blob(meta.get(10, row, 2))).end({6, 8})) return false;
    result = {{{Kind::I32}, {}, false}, {}, token, Builtin::IoRecord,
              name == "HeaderVersionNumber" ? 1u : 0xbeefcaceu};
    return true;
}

} // namespace resources
