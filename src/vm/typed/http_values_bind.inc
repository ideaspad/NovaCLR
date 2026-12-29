namespace http_values {
using namespace network_option;
constexpr uint32_t base = ip_operation_flag | option_operation_flag | 0xa00u;
enum class Op : uint32_t { Add, TryAdd, Get, TryGet, Join, JoinChar, Concat };

bool bind(const BindingRequest& request, Call& result) {
    const auto name = request.name;
    if (name != "Join" && name != "Concat" && name != "Add" && name != "TryAddWithoutValidation" &&
        name != "GetValues" && name != "TryGetValues") return false;
    auto sig = request.shape;
    constexpr Type sequence{Kind::IoRecord, header_values};
    const auto enumerable = [&] {
        return sig.take({0x15, 0x12}) && sig.runtime("IEnumerable`1", "System.Collections.Generic") &&
               (request.instantiated ? sig.take({1, 0x1e, 0}) : sig.take({1, 14}));
    };
    const auto emit = [&](Op op, Type type, std::initializer_list<Type> args) {
        const bool instance = name != "Join" && name != "Concat";
        result = {{type, args, instance}, instance ? http_record::record(BaseHeaders) : text,
                  request.token, Builtin::Uri, base | static_cast<uint32_t>(op)};
        return true;
    };
    if (name == "Join" || name == "Concat") {
        if (!request.runtime_owner("String") || !(request.instantiated ? sig.take({0x10, 1}) : sig.take({0})))
            return false;
        if (name == "Concat")
            return sig.take({1, 14}) && enumerable() && sig.end() && emit(Op::Concat, text, {sequence});
        if (!sig.take({2, 14})) return false;
        const bool ch = sig.take({3});
        return (ch || sig.take({14})) && enumerable() && sig.end() &&
               emit(ch ? Op::JoinChar : Op::Join, text, {ch ? integer : text, sequence});
    }
    if ((request.parent & 7u) != 1 || network_option::identity(request.module, request.parent >> 3) != BaseHeaders)
        return false;
    if (name == "GetValues")
        return sig.take({0x20, 1}) && enumerable() && sig.end({14}) && emit(Op::Get, sequence, {text});
    if (name == "TryGetValues")
        return sig.take({0x20, 2, 2, 14, 0x10}) && enumerable() && sig.end() &&
               emit(Op::TryGet, integer, {text, {Kind::HttpRecordRef, header_values}});
    const bool add = name == "Add";
    return (add ? sig.take({0x20, 2, 1, 14}) : sig.take({0x20, 2, 2, 14})) && enumerable() && sig.end() &&
           emit(add ? Op::Add : Op::TryAdd, add ? Type{} : integer, {text, sequence});
}
}  // namespace http_values
