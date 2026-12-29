#ifndef NOVACLR_VM_TYPED_PARAMETER_INVOKE_H
#define NOVACLR_VM_TYPED_PARAMETER_INVOKE_H

#include "vm/typed/index_parameters.h"
#include "vm/typed/member_query.h"
#include "vm/typed/parameter_default.h"

#include <array>

namespace novaclr::vm::typed {

// MethodBase and PropertyInfo expose abstract array slots. The objects in
// those arrays retain the fields projected by the VM. Field reads, calls
// and attribute tests execute the actual registered ParameterInfo bodies.
class ParameterInvocation final {
public:
    static constexpr uint32_t operation = 0x53000003u;
    enum class Source { Arguments, Indices, Attributes, Name, Position, Class, Token };

    static bool candidate(std::string_view name) {
        return name == "GetParameters" || name == "GetIndexParameters" || name == "get_Attributes" ||
               name == "get_Name" || name == "get_Position" || name == "get_ParameterType" ||
               name == "get_MetadataToken" || predicate(name) ||
               ParameterDefaultInvocation::candidate(name);
    }

    ParameterInvocation(const Module& core, uint32_t token) : image_(core.image), entry_(method(core, token)) {
        if (ParameterDefaultInvocation::candidate(entry_.name)) {
            defaults_ = std::make_unique<ParameterDefaultInvocation>(core, entry_);
            result_ = entry_.name == "get_HasDefaultValue" ? member_query::integer : Type{Kind::Object};
            bytes_ = defaults_->bytes();
            return;
        }
        if (entry_.name == "GetIndexParameters") {
            indices_ = std::make_unique<IndexParameterInvocation>(core, entry_);
            source_ = Source::Indices;
            owner_ = member_query::property;
            result_ = member_query::array(member_query::parameter_info);
            bytes_ = indices_->bytes();
            return;
        }
        if (entry_.name == "GetParameters") {
            require(entry_.type == "System.Reflection.MethodBase" &&
                    (entry_.flags & 0x457u) == 0x446u && !entry_.rva && !entry_.il_size);
            Shape sig(core, {entry_.signature_offset, entry_.signature_size});
            require(sig.take({0x20, 0, 0x1d, 0x12}) && named(core, sig, "System.Reflection", "ParameterInfo"));
            source_ = Source::Arguments;
            owner_ = member_query::method;
            result_ = member_query::array(member_query::parameter_info);
            return;
        }
        if (entry_.name == "get_MetadataToken") {
            require(entry_.type == "System.Reflection.ParameterInfo" && (entry_.flags & 0x457u) == 0x46u &&
                    Shape(core, {entry_.signature_offset, entry_.signature_size}).end({0x20, 0, 8}));
            const auto& impl = runtime_override(core, entry_);
            const auto& code = body(core, impl, 1, "System.Reflection.RuntimeParameterInfo");
            require(code.size() == 3 && code[0].op == 2 && code[1].op == 0x7b && code[2].op == 0x2a);
            field(core, impl, code[1].operand, 1);
            return;
        }
        const auto* getter = &entry_;
        if (predicate(entry_.name)) {
            Shape sig(core, {entry_.signature_offset, entry_.signature_size});
            require(sig.end({0x20, 0, 2}) && (entry_.flags & 0x457u) == 6);
            const auto& code = body(core, entry_, 2);
            require(code.size() == 7 && code[0].op == 2 && code[1].op == 0x6f &&
                    constant(code[2].op) && code[3].op == 0x5f && constant(code[4].op) &&
                    code[5].op == 0xfe03 && code[6].op == 0x2a);
            getter = &method(core, code[1].operand);
            require(getter->name == "get_Attributes" && core.owners.at(getter->token) == core.owners.at(token));
        }
        require((getter->flags & 0x457u) == 0x46u);
        const auto& code = body(core, *getter, 1);
        require(code.size() == 3 && code[0].op == 2 && code[1].op == 0x7b && code[2].op == 0x2a);
        field(core, *getter, code[1].operand);
    }

    const Image& image() const { return image_; }
    const Method& entry() const { return layers_.empty() ? entry_ : *layers_.front().method; }
    bool method_parameters() const { return owner_ == member_query::method; }
    const ParameterDefaultInvocation* defaults() const { return defaults_.get(); }
    const IndexParameterInvocation* indices() const { return indices_.get(); }
    size_t bytes() const { return bytes_; }
    size_t depth() const { return layers_.size(); }
    Call call(uint32_t token) const {
        return {{result_, {}, true}, owner_, token, Builtin::ImageQuery, operation};
    }

    template<class Value, class Tick, class Event, class Read>
    Value execute(Value self, const std::vector<Value>&, Tick tick, Event event, Read read) const {
        if (layers_.empty()) return read(source_, self);
        const auto run = [&](const auto& recurse, size_t level) -> Value {
            const auto& layer = layers_.at(level);
            std::array<Value, 2> stack{};
            size_t height = 0;
            for (const auto& ins : layer.code) {
                tick(*layer.method, ins);
                if (constant(ins.op)) {
                    stack[height++] = Value{ins.op < 0x1f ? ins.op - 0x16u : ins.operand};
                    continue;
                }
                switch (ins.op) {
                case 2: stack[height++] = self; break;
                case 0x7b: stack[0] = read(source_, stack[0]); break;
                case 0x6f: {
                    const auto& child = *layers_.at(level + 1).method;
                    event(*layer.method, ins, child, "enter");
                    try {
                        stack[0] = recurse(recurse, level + 1);
                    } catch (...) {
                        event(*layer.method, ins, child, "unwind");
                        throw;
                    }
                    event(*layer.method, ins, child, "return");
                    break;
                }
                case 0x5f: stack[0].bits &= stack[--height].bits; break;
                case 0xfe03: stack[0] = Value::number(stack[0].bits > stack[--height].bits); break;
                case 0x2a: return stack[0];
                default: require(false);
                }
            }
            throw metadata::ParseError{3, 0, "parameter getter falls through"};
        };
        return run(run, 0);
    }

private:
    static void require(bool ok) {
        if (!ok) throw metadata::ParseError{5, 0, "unsupported ParameterInfo method"};
    }
    static bool predicate(std::string_view name) {
        return name == "get_IsIn" || name == "get_IsOut" || name == "get_IsOptional" ||
               name == "get_IsRetval" || name == "get_IsLcid";
    }
    static bool constant(uint32_t op) { return op >= 0x15 && op <= 0x20; }

    static bool named(const Module& core, Shape& sig, std::string_view ns, std::string_view name) {
        uint32_t token = 0;
        if (!sig.type_def(token) || !sig.end()) return false;
        const auto& t = core.tables;
        const auto rid = token & 0xffffffu;
        return (t.get(2, rid, 0) & 7u) == 1 && t.string(t.get(2, rid, 1)) == name &&
               t.string(t.get(2, rid, 2)) == ns;
    }

    static const Method& method(const Module& core, uint32_t token) {
        const auto rid = token & 0xffffffu;
        require((token >> 24) == 6 && rid && rid <= core.image.methods.size());
        const auto& fn = core.image.methods.at(rid - 1);
        require(fn.token == token && fn.calling_convention == 0x20 && !fn.parameter_count && !fn.impl_flags);
        return fn;
    }

    static const Method& runtime_override(const Module& core, const Method& slot) {
        const auto* bytes = core.image.bytes.data();
        const auto declaration = core.owners.at(slot.token);
        const Method* found = nullptr;
        for (const auto& m : core.image.methods) {
            if (m.type != "System.Reflection.RuntimeParameterInfo" || m.name != slot.name ||
                (m.flags & 0x157u) != 0x46u || m.signature_size != slot.signature_size ||
                !std::equal(bytes + slot.signature_offset, bytes + slot.signature_offset + slot.signature_size,
                            bytes + m.signature_offset)) continue;
            const auto coded = core.tables.get(2, core.owners.at(m.token) & 0xffffffu, 3);
            require((coded & 3u) == 0 && (0x02000000u | (coded >> 2)) == declaration && !found);
            found = &m;
        }
        require(found != nullptr);
        return *found;
    }

    const std::vector<Instruction>& body(const Module& core, const Method& fn, uint32_t height,
                                         std::string_view expected_type = "System.Reflection.ParameterInfo") {
        require(fn.type == expected_type && fn.il_size && fn.il_size <= 64 &&
                !fn.has_sections && !fn.local_signature && fn.max_stack >= height && fn.max_stack <= 16);
        Function body;
        body.method = &fn;
        decode(core, body);
        for (const auto& i : body.code)
            require(!i.tail && !i.constraint && !i.read_only && !i.is_volatile && !i.alignment);
        bytes_ += fn.il_size;
        layers_.push_back({&fn, std::move(body.code)});
        return layers_.back().code;
    }

    void field(const Module& core, const Method& fn, uint32_t token, uint32_t access = 4) {
        const auto& t = core.tables;
        const auto rid = token & 0xffffffu;
        require((token >> 24) == 4 && rid && rid <= t.count(4) &&
                core.owners.at(token) == core.owners.at(fn.token) && (t.get(4, rid, 0) & 0x17u) == access);
        const auto name = t.string(t.get(4, rid, 1));
        Shape sig(core, {fn.signature_offset, fn.signature_size});
        Shape storage(core, t.blob(t.get(4, rid, 2)));
        require(sig.take({0x20, 0}) && storage.take({6}));
        if (fn.name == "get_Attributes") {
            require(name == "AttrsImpl" && sig.take({0x11}) && storage.take({0x11}) &&
                    named(core, sig, "System.Reflection", "ParameterAttributes") &&
                    named(core, storage, "System.Reflection", "ParameterAttributes"));
            source_ = Source::Attributes;
        } else if (fn.name == "get_ParameterType") {
            require(name == "ClassImpl" && sig.take({0x12}) && storage.take({0x12}) &&
                    named(core, sig, "System", "Type") && named(core, storage, "System", "Type"));
            source_ = Source::Class;
            result_ = member_query::type;
        } else if (fn.name == "get_Position") {
            require(name == "PositionImpl" && sig.end({8}) && storage.end({8}));
            source_ = Source::Position;
        } else if (fn.name == "get_MetadataToken") {
            require(name == "m_tkParamDef" && sig.end({8}) && storage.end({8}));
            source_ = Source::Token;
        } else {
            require(fn.name == "get_Name" && name == "NameImpl" && sig.end({14}) && storage.end({14}));
            source_ = Source::Name;
            result_ = member_query::text;
        }
    }

    struct Layer {
        const Method* method;
        std::vector<Instruction> code;
    };
    const Image& image_;
    const Method& entry_;
    std::unique_ptr<ParameterDefaultInvocation> defaults_;
    std::unique_ptr<IndexParameterInvocation> indices_;
    std::vector<Layer> layers_;
    size_t bytes_ = 0;
    Source source_ = Source::Arguments;
    Type owner_ = member_query::parameter_info;
    Type result_ = member_query::integer;
};

}  // namespace novaclr::vm::typed

#endif
