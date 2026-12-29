#include "vm/typed/string_join.h"

namespace novaclr::vm::typed {

bool bind_string_join(const BindingRequest& request, Call& result) {
    if (request.instantiated) return false;
    const bool append = request.name == "AppendJoin";
    const bool concat = request.name == "Concat";
    auto s = request.shape;
    if (append) {
        if (!request.runtime_owner("StringBuilder", "System.Text") ||
            !s.take({0x20, 2, 0x12}) || !s.runtime("StringBuilder", "System.Text")) return false;
    } else {
        if ((!concat && request.name != "Join") || !request.runtime_owner("String") ||
            !s.take({0, static_cast<uint8_t>(concat ? 1 : 2), 0x0e})) return false;
    }
    constexpr Type text{Kind::String};
    constexpr Type builder{Kind::Builder};
    std::vector<Type> args;
    if (!concat) {
        if (s.take({3})) args.push_back({Kind::I32});
        else if (s.take({0x0e})) args.push_back(text);
        else return false;
    }
    if (!s.take({0x15, 0x11}) || !s.runtime("ReadOnlySpan`1")) return false;
    if (s.end({1, 0x0e})) args.push_back({Kind::ReadOnlyStringSpan});
    else if (s.end({1, 0x1c})) args.push_back({Kind::ReadOnlyObjectSpan});
    else return false;
    result = {{append ? builder : text, args, append}, append ? builder : Type{},
              request.token, Builtin::StringJoin};
    return true;
}

}  // namespace novaclr::vm::typed

#include "vm/typed/linked_string_ops.inc"
