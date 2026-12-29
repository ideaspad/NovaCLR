namespace console_io {
inline constexpr auto scope =
    "System.Console, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr uint32_t tag = 0x04000000u;
inline constexpr uint32_t get = 1, set = 4;
inline bool owns(uint32_t id) { return (id & 0xff000000u) == tag; }

inline bool bind(const BindingRequest& request, Call& result) {
    const auto method = request.name;
    auto shape = request.shape;
    if (method == "Write" || method == "WriteLine") {
        // Console's static overloads use the TextWriter value representations.
        // The lower tag for composite formatting is retained for redispatch.
        if (!completion::bind_format(request, result, 0) && !bind_writer(request, writer, result, 0)) return false;
        result.signature.instance = false;
        result.owner = {};
        result.id |= tag;
        return true;
    }
    const auto emit = [&](uint32_t op, Type out, std::vector<Type> args = {}) {
        result = {{out, args, false}, {}, request.token, Builtin::IoRecord, tag | op};
        return true;
    };
    if (method == "Read") return shape.end({0, 0, 8}) && emit(Read, {Kind::I32});
    if (method == "ReadLine") return shape.end({0, 0, 14}) && emit(Line, {Kind::String});
    const bool assign = method == "SetIn" || method == "SetOut" || method == "SetError";
    if (!assign && method != "get_In" && method != "get_Out" && method != "get_Error") return false;
    const uint32_t index = method == "SetIn" || method == "get_In" ? 0 :
                           method == "SetOut" || method == "get_Out" ? 1 : 2;
    if (assign ? !shape.take({0, 1, 1, 18}) : !shape.take({0, 0, 18})) return false;
    if (!shape.runtime(index ? "TextWriter" : "TextReader", "System.IO") || !shape.end()) return false;
    const auto type = index ? writer : reader;
    return assign ? emit(set + index, {}, {type}) : emit(get + index, type);
}
} // namespace console_io
