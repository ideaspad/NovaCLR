#ifndef NOVACLR_VM_TYPED_PROPERTY_INVOKE_H
#define NOVACLR_VM_TYPED_PROPERTY_INVOKE_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/parameter_default.h"

#include <array>

namespace novaclr::vm::typed {

// PropertyInfo's short and indexed overloads have IL. Resolve each callvirt
// inside that same image, verify the stack and execute the decoded bodies.
// Only the final abstract slot on a VM-owned PropertyInfo is a service.
class PropertyInvocation final {
public:
    static constexpr uint32_t operation = 0x53000002u;

    PropertyInvocation(const Module& core, uint32_t token) : image_(core.image), missing_(core) {
        const auto& first = method(core, token);
        write_ = first.name == "SetValue";
        require(write_ || first.name == "GetValue");
        auto arity = first.parameter_count;
        for (;;) {
            const auto& current = method(core, token);
            require(current.type == "System.Reflection.PropertyInfo" && current.name == first.name &&
                    current.calling_convention == 0x20 && !current.impl_flags && current.parameter_count == arity);
            Shape sig(core, {current.signature_offset, current.signature_size});
            require(sig.take({0x20, static_cast<uint8_t>(arity)}) &&
                    (write_ ? sig.take({1, 0x1c, 0x1c}) : sig.take({0x1c, 0x1c})));
            const auto flags = current.flags & 0x457u;
            if (arity == 5u + write_) {
                require(flags == 0x446u && !current.rva && !current.il_size);
                check_service(core, sig);
                slot_ = &current;
                return;
            }
            const bool indexed = arity == 2u + write_;
            require(indexed ? (flags == 0x46 && sig.end({0x1d, 0x1c})) :
                              (arity == 1u + write_ && flags == 6 && sig.end()));
            require(current.il_size && current.il_size <= 64 && !current.local_signature && !current.has_sections &&
                    current.max_stack <= 16);
            Function fn;
            fn.method = &current;
            decode(core, fn);
            token = validate(fn, indexed);
            arity = (indexed ? 5u : 2u) + write_;
            layers_.push_back({&current, std::move(fn.code)});
            bytes_ += current.il_size;
        }
    }

    const Image& image() const { return image_; }
    const Method& entry() const { return layers_.empty() ? *slot_ : *layers_.front().method; }
    bool write() const { return write_; }
    size_t depth() const { return layers_.size(); }
    size_t bytes() const { return bytes_ + missing_.bytes(); }
    const ParameterDefaultInvocation& missing() const { return missing_; }

    Call call(uint32_t token) const {
        constexpr Type object{Kind::Object}, array{Kind::ObjectArray};
        Signature sig{write_ ? Type{Kind::Void} : object, {object}, true};
        if (write_) sig.parameters.push_back(object);
        if (layers_.empty()) sig.parameters.insert(sig.parameters.end(), {{Kind::I32}, object, array, object});
        else if (entry().parameter_count == 2u + write_) sig.parameters.push_back(array);
        return {std::move(sig), {Kind::ReflectedProperty}, token, Builtin::ImageQuery, operation};
    }

    template<class Value, class Tick, class Event, class Dispatch>
    Value execute(Value self, const std::vector<Value>& args, Tick tick, Event event, Dispatch dispatch) const {
        using Stack = std::array<Value, 7>;
        Stack input{};
        input[0] = self;
        for (size_t i = 0; i < args.size(); ++i) input.at(i + 1) = args[i];
        const auto run = [&](const auto& recurse, size_t level, const Stack& locals,
                             const Instruction* callsite) -> Value {
            if (level == layers_.size())
                return dispatch(locals, level ? *layers_[level - 1].method : *slot_, callsite);
            const auto& layer = layers_[level];
            Stack stack{};
            size_t height = 0;
            Value result{};
            for (const auto& ins : layer.code) {
                tick(*layer.method, ins);
                switch (ins.op) {
                case 0x00: break;
                case 0x02: case 0x03: case 0x04: case 0x05: stack[height++] = locals[ins.op - 2]; break;
                case 0x14: stack[height++] = Value{0, Kind::Null}; break;
                case 0x16: stack[height++] = Value::number(0); break;
                case 0x6f: {
                    const auto* child = level + 1 < layers_.size() ? layers_[level + 1].method : slot_;
                    const bool service = child == slot_;
                    event(*layer.method, ins, *child, service ? "service" : "enter");
                    try {
                        result = recurse(recurse, level + 1, stack, &ins);
                    } catch (...) {
                        if (!service) event(*layer.method, ins, *child, "unwind");
                        throw;
                    }
                    if (!service) event(*layer.method, ins, *child, "return");
                    break;
                }
                case 0x2a: return result;
                default: require(false);
                }
            }
            throw metadata::ParseError{3, 0, "property wrapper falls through"};
        };
        return run(run, 0, input, nullptr);
    }

private:
    static void require(bool valid) {
        if (!valid) throw metadata::ParseError{5, 0, "unsupported property dispatch shape"};
    }

    static const Method& method(const Module& core, uint32_t token) {
        const auto row = token & 0xffffffu;
        require((token >> 24) == 6 && row && row <= core.image.methods.size());
        const auto& result = core.image.methods.at(row - 1);
        require(result.token == token);
        return result;
    }

    static void check_service(const Module& core, Shape& sig) {
        const auto named = [&](std::string_view space, std::string_view name) {
            uint32_t type = 0;
            if (!sig.type_def(type)) return false;
            const auto row = type & 0xffffffu;
            const auto& t = core.tables;
            return (t.get(2, row, 0) & 7u) == 1 && t.string(t.get(2, row, 1)) == name &&
                   t.string(t.get(2, row, 2)) == space;
        };
        require(sig.take({0x11}) && named("System.Reflection", "BindingFlags") &&
                sig.take({0x12}) && named("System.Reflection", "Binder") &&
                sig.take({0x1d, 0x1c, 0x12}) && named("System.Globalization", "CultureInfo") && sig.end());
    }

    uint32_t validate(const Function& fn, bool indexed) const {
        // A forwarding call must preserve both object arguments and the
        // index, with only the declared null and zero defaults inserted.
        constexpr int nil = -1, zero = -2;
        std::vector<int> expected{0, 1};
        if (write_) expected.push_back(2);
        if (indexed) expected.insert(expected.end(), {zero, nil, write_ ? 3 : 2});
        expected.push_back(nil);
        require(fn.method->max_stack >= expected.size() && !fn.code.empty() && fn.code.back().op == 0x2a);
        std::vector<int> stack;
        uint32_t next = 0;
        for (const auto& ins : fn.code) {
            require(!ins.tail && !ins.constraint && !ins.read_only && !ins.is_volatile && !ins.alignment);
            if (ins.op == 0) continue;
            if (ins.op == 0x2a) {
                require(next && &ins == &fn.code.back());
                return next;
            }
            require(!next);
            if (ins.op == 0x6f) {
                require(stack == expected && ins.operand);
                next = ins.operand;
            } else if (ins.op >= 2 && ins.op <= 5) stack.push_back(static_cast<int>(ins.op - 2));
            else if (ins.op == 0x14) stack.push_back(nil);
            else if (ins.op == 0x16) stack.push_back(zero);
            else require(false);
        }
        throw metadata::ParseError{3, 0, "missing property dispatch target"};
    }

    struct Layer {
        const Method* method;
        std::vector<Instruction> code;
    };

    const Image& image_;
    const ParameterDefaultInvocation missing_;
    std::vector<Layer> layers_;
    const Method* slot_ = nullptr;
    size_t bytes_ = 0;
    bool write_ = false;
};

}  // namespace novaclr::vm::typed

#endif
