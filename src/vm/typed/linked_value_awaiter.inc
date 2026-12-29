#include "vm/typed/linked_value_awaiter.h"

namespace novaclr::vm::typed {
namespace awaiter_detail {

constexpr uint32_t mask = 0x00ffffffu;

inline void require(bool valid) {
    if (!valid) throw metadata::ParseError{5, 0, "unsupported linked value awaiter"};
}

inline bool closed(Shape shape, uint32_t owner) {
    uint32_t definition = 0;
    return shape.take({0x15, 0x11}) && shape.type_def(definition) && definition == owner &&
           shape.end({1, 0x13, 0});
}

inline bool member(Shape shape, uint32_t value_type, bool ctor) {
    return (ctor ? shape.take({0x20, 1, 1, 0x10}) : shape.take({6})) && closed(shape, value_type);
}

inline uint32_t end(const Module& core, uint32_t row, uint32_t column, uint32_t table) {
    const auto& t = core.tables;
    return row == t.count(2) ? t.count(table) + 1 : t.get(2, row + 1, column);
}

inline uint32_t owner(const Module& core, uint32_t token, bool awaiter) {
    const auto& t = core.tables;
    const auto row = token & mask;
    require(token >> 24 == 2 && row && row <= t.count(2) &&
            t.get(2, row, 0) == (awaiter ? 0x100109u : 0x100101u) &&
            t.string(t.get(2, row, 1)) == (awaiter ? "ValueTaskAwaiter`1" : "ValueTask`1") &&
            t.string(t.get(2, row, 2)) == (awaiter ? "System.Runtime.CompilerServices" : "System.Threading.Tasks"));
    const auto base = t.get(2, row, 3);
    require(!(base & 3u) && (base >> 2) && (base >> 2) <= t.count(2) &&
            t.string(t.get(2, base >> 2, 1)) == "ValueType" && t.string(t.get(2, base >> 2, 2)) == "System");
    uint32_t parameter = 0;
    for (uint32_t i = 1; i <= t.count(42); ++i) {
        if (t.get(42, i, 2) != row << 1) continue;
        require(!parameter && !t.get(42, i, 0) && !t.get(42, i, 1));
        parameter = i;
    }
    require(parameter != 0);
    for (uint32_t i = 1; i <= t.count(44); ++i) require(t.get(44, i, 0) != parameter);
    return row;
}

inline void reference(const Module& core, uint32_t token, uint32_t awaiter_type,
                      uint32_t value_type, bool ctor) {
    const auto& t = core.tables;
    const auto row = token & mask;
    require(token >> 24 == 10 && row && row <= t.count(10) &&
            t.string(t.get(10, row, 1)) == (ctor ? ".ctor" : "_value") &&
            member(Shape(core, t.blob(t.get(10, row, 2))), value_type, ctor));
    const auto parent = t.get(10, row, 0);
    require((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27) &&
            closed(Shape(core, t.blob(t.get(27, parent >> 3, 0))), awaiter_type));
}

inline const Method& at(const Module& core, uint32_t token) {
    const auto row = token & mask;
    require(token >> 24 == 6 && row && row <= core.image.methods.size());
    const auto& method = core.image.methods[row - 1];
    require(method.token == token);
    return method;
}

inline void read_body(const Module& core, const Method& method, bool ctor, Function& fn,
                      uint32_t value_type, uint32_t awaiter_type) {
    require(method.flags == (ctor ? 0x1883u : 0x86u) && !(method.impl_flags & ~0x100u) &&
            method.calling_convention == 0x20 && method.parameter_count == (ctor ? 1u : 0u) &&
            method.il_size && method.il_size <= 128 && method.max_stack && !method.has_sections &&
            !method.local_signature && !method.local_count);
    fn.method = &method;
    fn.origin = &core.image;
    fn.owner = ctor ? awaiter_type : value_type;
    decode(core, fn);
    enum class Slot { Source, Destination, Value, Awaiter };
    std::array<Slot, 2> stack{};
    size_t n = 0;
    const auto push = [&](Slot item) {
        require(n < stack.size() && n < method.max_stack);
        stack[n++] = item;
    };
    const auto pop = [&](Slot expected) {
        require(n && stack[--n] == expected);
    };
    bool initialized = false, returned = false;
    for (const auto& ins : fn.code) {
        require(!returned && !ins.tail && !ins.constraint && !ins.alignment && !ins.read_only && !ins.is_volatile);
        switch (ins.op) {
        case 0: break;
        case 0x02: case 0x03: case 0x0e: case 0xfe09:
            require(ins.operand <= static_cast<uint32_t>(ctor));
            push(ctor && !ins.operand ? Slot::Destination : Slot::Source);
            break;
        case 0x71: {
            pop(Slot::Source);
            const auto row = ins.operand & mask;
            require(ctor && ins.operand >> 24 == 27 && row && row <= core.tables.count(27) &&
                    closed(Shape(core, core.tables.blob(core.tables.get(27, row, 0))), value_type));
            push(Slot::Value);
            break;
        }
        case 0x7d:
            require(ctor && !initialized);
            reference(core, ins.operand, awaiter_type, value_type, false);
            pop(Slot::Value);
            pop(Slot::Destination);
            initialized = true;
            break;
        case 0x73:
            require(!ctor);
            reference(core, ins.operand, awaiter_type, value_type, true);
            pop(Slot::Source);
            push(Slot::Awaiter);
            break;
        case 0x2a:
            if (ctor) require(initialized);
            else pop(Slot::Awaiter);
            require(!n);
            returned = true;
            break;
        default: require(false);
        }
    }
    require(returned);
}

}  // namespace awaiter_detail

#include "vm/typed/linked_value_keep_bind.inc"
#include "vm/typed/linked_value_read_bind.inc"
#include "vm/typed/linked_value_init_bind.inc"

LinkedValueAwaiter::LinkedValueAwaiter(const Module& core, uint32_t getter, uint32_t value_type,
                                       uint32_t awaiter_type, const Call& call)
    : image_(core.image), input_(call.owner), output_(call.signature.result) {
    using namespace awaiter_detail;
    const auto& t = core.tables;
    require(candidate(call));
    if (!call.signature.instance) {
        completed_ = true;
        entry_ = completed_body(core, at(core, getter), call.owner.kind == Kind::ValueTaskInt);
        require(entry_.owner == value_type);
        return;
    }
    const bool plain = call.owner == Type{Kind::ValueTaskInt, 1};
    const auto input = plain ? plain_owner(core, value_type) : owner(core, value_type, false);
    const auto output = plain ? 0 : owner(core, awaiter_type, true);
    if (call.builtin == Builtin::TaskValue && call.id == static_cast<uint32_t>(TaskOp::Preserve)) {
        bind_preserve(core, getter, value_type, awaiter_type, call);
        return;
    }
    if (call.builtin == Builtin::TaskValueCtor) {
        argument_ = call.signature.parameters.front();
        bind_initializer(core, getter, value_type);
        return;
    }
    if (call.id != static_cast<uint32_t>(TaskOp::GetAwaiter)) {
        read_ = std::make_unique<LinkedValueRead>(core, getter, value_type, awaiter_type, call);
        return;
    }
    const auto& entry = at(core, getter);
    Shape signature(core, {entry.signature_offset, entry.signature_size});
    require(entry.name == "GetAwaiter" && (getter & mask) >= t.get(2, input, 5) &&
            (getter & mask) < end(core, input, 5, 6) && signature.take({0x20, 0}) &&
            closed(signature, awaiter_type));
    const auto field = t.get(2, output, 4);
    require(field && end(core, output, 4, 4) == field + 1 && t.get(4, field, 0) == 0x21 &&
            t.string(t.get(4, field, 1)) == "_value" &&
            member(Shape(core, t.blob(t.get(4, field, 2))), value_type, false));
    const Method* ctor = nullptr;
    for (auto row = t.get(2, output, 5); row < end(core, output, 5, 6); ++row) {
        const auto& method = at(core, 0x06000000u | row);
        require(method.name != ".cctor");
        if (method.name != ".ctor" ||
            !member(Shape(core, {method.signature_offset, method.signature_size}), value_type, true)) continue;
        require(!ctor);
        ctor = &method;
        const auto arg = t.get(6, row, 5);
        const auto after = row == t.count(6) ? t.count(8) + 1 : t.get(6, row + 1, 5);
        require(arg && after == arg + 1 && t.get(8, arg, 0) == 1 && t.get(8, arg, 1) == 1);
    }
    require(ctor);
    read_body(core, entry, false, entry_, value_type, awaiter_type);
    read_body(core, *ctor, true, copy_, value_type, awaiter_type);
}

}  // namespace novaclr::vm::typed
