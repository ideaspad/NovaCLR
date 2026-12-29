#ifndef NOVACLR_VM_TYPED_METHOD_INVOKE_H
#define NOVACLR_VM_TYPED_METHOD_INVOKE_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/parameter_default.h"

#include <array>

namespace novaclr::vm::typed {

// MethodBase.Invoke(object, object[]) is ordinary CoreLib IL. Only the
// abstract, five-argument dispatch on a VM-owned MethodInfo is a service.
// Retain the decoded wrapper and both original MethodDefs for execution and
// audit. An unregistered, unresolved or different body has no native fallback.
class MethodInvocation final {
public:
    static constexpr uint32_t operation = 0x53000001u;

    MethodInvocation(const Module& core, uint32_t method) : image_(core.image), entry_(at(core, method)), missing_(core) {
        require(entry_.type == "System.Reflection.MethodBase" && entry_.name == "Invoke" &&
                entry_.calling_convention == 0x20 && !entry_.impl_flags);
        if (entry_.parameter_count == 5) {
            slot_ = &service(core, method);
            return;
        }
        Shape signature(core, {entry_.signature_offset, entry_.signature_size});
        require(entry_.parameter_count == 2 && (entry_.flags & 0x457u) == 6 &&
                signature.end({0x20, 2, 0x1c, 0x1c, 0x1d, 0x1c}) && entry_.il_size && entry_.il_size <= 64 &&
                entry_.max_stack >= 6 && entry_.max_stack <= 16 && !entry_.local_signature && !entry_.has_sections);
        Function fn;
        fn.method = &entry_;
        decode(core, fn);
        // Check the stack and argument provenance. Reordering object
        // references or binding to a similarly named slot must fail closed.
        std::array<int, 6> stack{};
        size_t count = 0;
        constexpr int nil = -1, zero = -2;
        for (const auto& ins : fn.code) {
            require(!ins.tail && !ins.constraint && !ins.read_only && !ins.is_volatile && !ins.alignment);
            if (!ins.op) continue;
            if (ins.op == 0x2a) {
                require(slot_ && &ins == &fn.code.back());
                continue;
            }
            require(!slot_);
            if (ins.op == 0x6f) {
                require(count == 6 && stack == std::array<int, 6>{0, 1, zero, nil, 2, nil});
                slot_ = &service(core, ins.operand);
                continue;
            }
            require(count < stack.size());
            if (ins.op >= 2 && ins.op <= 4) stack[count++] = static_cast<int>(ins.op - 2);
            else if (ins.op == 0x14) stack[count++] = nil;
            else if (ins.op == 0x16) stack[count++] = zero;
            else require(false);
        }
        require(slot_ && fn.code.back().op == 0x2a);
        code_ = std::move(fn.code);
    }

    Call call(uint32_t token) const {
        constexpr Type object{Kind::Object}, array{Kind::ObjectArray};
        Signature signature{object, {object, array}, true};
        if (!wrapped()) signature.parameters = {object, {Kind::I32}, object, array, object};
        return {std::move(signature), {Kind::MethodInfo}, token, Builtin::ImageQuery, operation};
    }

    const Image& image() const { return image_; }
    const Method& entry() const { return entry_; }
    const Method& slot() const { return *slot_; }
    bool wrapped() const { return !code_.empty(); }
    size_t bytes() const { return entry_.il_size + missing_.bytes(); }
    const ParameterDefaultInvocation& missing() const { return missing_; }

    template<class Value, class Tick, class Dispatch>
    Value execute(Value receiver, const std::vector<Value>& args, Tick tick, Dispatch dispatch) const {
        if (!wrapped()) return dispatch(nullptr, receiver, args.at(0), args.at(1), args.at(2), args.at(3), args.at(4));
        std::array<Value, 6> stack{};
        size_t top = 0;
        Value result{};
        for (const auto& ins : code_) {
            tick(ins);
            switch (ins.op) {
            case 0x00: break;
            case 0x02: stack[top++] = receiver; break;
            case 0x03: case 0x04: stack[top++] = args.at(ins.op - 3); break;
            case 0x14: stack[top++] = Value{0, Kind::Null}; break;
            case 0x16: stack[top++] = Value::number(0); break;
            case 0x6f: result = dispatch(&ins, stack[0], stack[1], stack[2], stack[3], stack[4], stack[5]); break;
            case 0x2a: return result;
            default: require(false);
            }
        }
        throw metadata::ParseError{3, 0, "reflection wrapper falls through"};
    }

private:
    static void require(bool valid) {
        if (!valid) throw metadata::ParseError{5, 0, "unsupported reflection dispatch shape"};
    }

    static const Method& at(const Module& core, uint32_t token) {
        const auto rid = token & 0xffffffu;
        require((token >> 24) == 6 && rid && rid <= core.image.methods.size());
        const auto& method = core.image.methods.at(rid - 1);
        require(method.token == token);
        return method;
    }

    static const Method& service(const Module& core, uint32_t token) {
        const auto& method = at(core, token);
        // All three named operands must refer to top-level definitions
        // in the selected CoreLib, with the declared value/class tags.
        Shape shape(core, {method.signature_offset, method.signature_size});
        const auto named = [&](std::string_view ns, std::string_view name) {
            uint32_t type = 0;
            if (!shape.type_def(type)) return false;
            const auto row = type & 0xffffffu;
            const auto& t = core.tables;
            return (t.get(2, row, 0) & 7u) == 1 && t.string(t.get(2, row, 1)) == name &&
                   t.string(t.get(2, row, 2)) == ns;
        };
        require(method.type == "System.Reflection.MethodBase" && method.name == "Invoke" &&
                (method.flags & 0x457u) == 0x446u && !method.rva && !method.il_size && !method.impl_flags &&
                shape.take({0x20, 5, 0x1c, 0x1c, 0x11}) && named("System.Reflection", "BindingFlags") &&
                shape.take({0x12}) && named("System.Reflection", "Binder") &&
                shape.take({0x1d, 0x1c, 0x12}) && named("System.Globalization", "CultureInfo") && shape.end());
        return method;
    }

    const Image& image_;
    const Method& entry_;
    const ParameterDefaultInvocation missing_;
    const Method* slot_ = nullptr;
    std::vector<Instruction> code_;
};

}  // namespace novaclr::vm::typed

#endif
