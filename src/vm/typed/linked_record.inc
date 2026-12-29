// Included by managed_calls.cpp so the image-owned graph outlives every site.
#include "vm/typed/appdomain.h"
#include "vm/typed/dispatch.h"
#include "vm/typed/linked_record.h"
#include "vm/typed/linked_signature.h"

namespace novaclr::vm::typed {
namespace record_il {

inline void require(bool condition, const char* reason) {
    if (!condition) throw metadata::ParseError{5, 0, reason};
}

// Private layout access is limited to the registered .NET 10.0.14 image.
// The caller and its forwarded declaration are resolved before this check.
inline void check_image(const Module& core) {
    constexpr std::string_view hash = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
    constexpr auto hex = "0123456789abcdef";
    size_t i = 0;
    require(linked_core_module(core), "invalid record implementation");
    for (const auto b : core.image.sha256) {
        require(hash[i++] == hex[b >> 4] && hash[i++] == hex[b & 15], "unverified record layout");
    }
}

inline uint32_t layout(const Module& core, uint32_t type) {
    const auto& t = core.tables;
    const auto row = type & 0xffffffu;
    const auto& cls = core.classes.at(type);
    require((type >> 24) == 2 && cls.sealed && !cls.value_type && !cls.generic && !cls.initializer &&
            t.string(t.get(2, row, 1)) == "Version" && t.string(t.get(2, row, 2)) == "System" &&
            (t.get(2, row, 0) & 0x1fu) == 1 && (cls.base >> 24) == 2 &&
            t.get(2, row, 3) == ((cls.base & 0xffffffu) << 2), "invalid record type");
    const auto base = cls.base & 0xffffffu;
    require(t.string(t.get(2, base, 1)) == "Object" && t.string(t.get(2, base, 2)) == "System" &&
            !t.get(2, base, 3) && !core.classes.at(cls.base).initializer, "invalid record base");
    constexpr std::array<std::string_view, 4> names{"_Major", "_Minor", "_Build", "_Revision"};
    const auto first = t.get(2, row, 4);
    const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
    require(first && end >= first && end - first == names.size(), "invalid record field count");
    for (auto rid = first; rid < end; ++rid) {
        const auto sig = t.blob(t.get(4, rid, 2));
        require(core.owners.at(0x04000000u | rid) == type && t.get(4, rid, 0) == 0x21 &&
                t.string(t.get(4, rid, 1)) == names[rid - first] && sig.size == 2 &&
                core.image.bytes.at(sig.offset) == 6 && core.image.bytes.at(sig.offset + 1) == 8,
                "invalid readonly record field");
    }
    return 0x04000000u | first;
}

enum Body : size_t { Entry, Copy, Base };
enum class Tag { Source, Destination, Integer, Fresh, MemberwiseResult, Empty };
struct Slot {
    Tag tag;
    uint32_t bits = 0;
};

}  // namespace record_il

// The same checked stack walk is used for validation (without a domain)
// and execution. Only newobj introduces a fresh destination. stfld cannot
// mutate the source, alias an unrelated handle or escape before base init.
struct LinkedRecord::Activation {
    const LinkedRecord& graph;
    AppDomainState* domain;
    uint64_t& budget;
    Trace* trace;
    const Memberwise* memberwise = nullptr;
    Number service_result{};
    std::array<int32_t, 4> payload{};

    record_il::Slot run(record_il::Body body, uint32_t source, uint32_t depth) {
        using namespace record_il;
        const auto& fn = graph.bodies_.at(body);
        const auto& method = *fn.method;
        if (!depth) throw ir::Error{7, method.token, 0, "record call depth", fn.origin};
        const bool ctor = method.name == ".ctor";
        bool initialized = body == Base;
        std::array<Slot, 8> stack{};
        size_t top = 0;
        const auto push = [&](Slot slot) {
            require(top < method.max_stack && top < stack.size(), "record stack overflow");
            stack[top++] = slot;
        };
        const auto pop = [&](Tag tag) {
            require(top && stack[top - 1].tag == tag, "wrong record operand");
            return stack[--top].bits;
        };
        for (const auto& ins : fn.code) {
            if (!budget) throw ir::Error{7, method.token, ins.il, "record instruction budget", fn.origin};
            --budget;
            const auto call = [&](Body next, uint32_t input) {
                const auto* child = graph.bodies_[next].method;
                require(child && ins.operand == child->token, "wrong record constructor edge");
                const auto emit = [&](const char* stage) {
                    if (trace) trace->events.at(trace->count++) = {&method, &ins, child, stage};
                };
                emit("enter");
                const auto value = run(next, input, depth - 1);
                require(value.tag == Tag::Empty, "invalid constructor result");
                emit("return");
            };
            switch (ins.op) {
            case 0x02:
                push(ctor ? Slot{Tag::Destination} : Slot{Tag::Source, source});
                break;
            case 0x03:
                require(body == Copy, "missing record argument");
                push({Tag::Source, source});
                break;
            case 0x15: case 0x1f: case 0x20:
                push({Tag::Integer, ins.operand});
                break;
            case 0x5f: case 0x63: {
                const auto right = pop(Tag::Integer);
                const auto left = pop(Tag::Integer);
                const auto result = numeric_binary(ins.op, {Kind::I32, left}, {Kind::I32, right});
                push({Tag::Integer, static_cast<uint32_t>(result.bits)});
                break;
            }
            case 0x68: {
                const auto result = numeric_unary(ins.op, {Kind::I32, pop(Tag::Integer)});
                push({Tag::Integer, static_cast<uint32_t>(result.bits)});
                break;
            }
            case 0x73:
                require(body == Entry && !ctor && !initialized, "invalid record allocation");
                call(Copy, pop(Tag::Source));
                initialized = true;
                push({Tag::Fresh});
                break;
            case 0x28:
                if (graph.memberwise_) {
                    require(body == Entry && !ctor && !initialized && graph.memberwise_->token == ins.operand &&
                            pop(Tag::Source) == source, "invalid memberwise receiver");
                    if (domain) {
                        require(memberwise && *memberwise, "missing memberwise service");
                        service_result = (*memberwise)();
                    }
                    initialized = true;
                    push({Tag::MemberwiseResult});
                    break;
                }
                require(ctor && !initialized, "invalid record base call");
                pop(Tag::Destination);
                call(Base, 0);
                initialized = true;
                break;
            case 0x7b: case 0x7d: {
                const auto field = ins.operand - graph.first_field_;
                require(body != Base && field < payload.size(), "field outside the record");
                if (ins.op == 0x7b) {
                    const auto id = pop(Tag::Source);
                    const auto value = domain ? domain->version_fields(id)[field] : 0;
                    push({Tag::Integer, static_cast<uint32_t>(value)});
                } else {
                    require(ctor && initialized, "record write outside initialized constructor");
                    const auto value = pop(Tag::Integer);
                    pop(Tag::Destination);
                    payload[field] = static_cast<int32_t>(value);
                }
                break;
            }
            case 0x2a: {
                require(&ins == &fn.code.back(), "trailing record instructions");
                if (ctor) {
                    require(!top && initialized, "incomplete record initialization");
                    return {Tag::Empty};
                }
                const auto result = fn.signature.result.kind != Kind::Object ? Tag::Integer :
                    graph.memberwise_ ? Tag::MemberwiseResult : graph.first_field_ ? Tag::Fresh : Tag::Source;
                require(top == 1, "invalid record return stack");
                return {result, pop(result)};
            }
            default:
                throw metadata::ParseError{5, 0, "unsupported record instruction"};
            }
        }
        throw metadata::ParseError{5, 0, "missing record return"};
    }
};

LinkedRecord::LinkedRecord(const Module& source, uint32_t member, const Module& core, uint32_t declaration,
                           Type receiver, const std::map<Kind, uint32_t>& implementations)
    : receiver_(receiver) {
    using namespace record_il;
    check_image(core);
    overrides_ = imported_interface_targets(source, member, core, declaration);
    const auto& slot = core.image.methods.at((declaration & 0xffffffu) - 1);
    require(slot.token == declaration && slot.type == "System.ICloneable" && slot.name == "Clone" &&
            slot.flags == 0x5c6 && !slot.impl_flags && !slot.parameter_count && !slot.rva &&
            slot.signature_size == 3 && core.image.bytes.at(slot.signature_offset) == 0x20 &&
            !core.image.bytes.at(slot.signature_offset + 1) && core.image.bytes.at(slot.signature_offset + 2) == 0x1c,
            "invalid interface clone declaration");
    auto& fn = bodies_[Entry];
    fn.method = &slot;
    fn.owner = core.owners.at(declaration);
    fn.origin = &core.image;
    fn.signature = {{Kind::Object}, {}, true};
    for (const auto& [kind, owner] : implementations) {
        const auto token = direct_interface_target(core, declaration, owner);
        auto graph = std::make_unique<LinkedRecord>(core, token, owner, Type{kind, owner});
        bytes_ += graph->bytes();
        implementations_.emplace(kind, std::move(graph));
    }
    require(!implementations_.empty(), "missing interface implementations");
}

LinkedRecord::LinkedRecord(const Module& core, uint32_t token, uint32_t owner, Type receiver)
    : receiver_(receiver) {
    using namespace record_il;
    check_image(core);
    const bool record = receiver.kind == Kind::AppDomain;
    const bool memberwise = receiver.kind == Kind::Array || receiver.kind == Kind::Delegate;
    const auto type = record ? "System.Version" : receiver.kind == Kind::String ? "System.String" :
        receiver.kind == Kind::Array ? "System.Array" : receiver.kind == Kind::Delegate ? "System.Delegate" : "";
    if (record) first_field_ = layout(core, owner);
    const auto& t = core.tables;
    const auto bind = [&](Body body, uint32_t key) {
        const auto rid = key & 0xffffffu;
        require(key >> 24 == 6 && rid && rid <= core.image.methods.size(), "expected record MethodDef");
        const auto& method = core.image.methods.at(rid - 1);
        const auto declaring = body == Base ? core.classes.at(owner).base : owner;
        const auto sig = t.blob(t.get(6, rid, 4));
        require(method.token == key && method.name == t.string(t.get(6, rid, 3)) &&
                method.type == (body == Base ? "System.Object" : type) &&
                method.flags == t.get(6, rid, 2) && !method.impl_flags && !t.get(6, rid, 1) &&
                method.rva && method.rva == t.get(6, rid, 0) && core.owners.at(key) == declaring &&
                sig.offset == method.signature_offset && sig.size == method.signature_size &&
                method.calling_convention == 0x20 && method.parameter_count == (body == Copy ? 1u : 0u),
                "invalid record MethodDef");
        const auto* data = core.image.bytes.data() + sig.offset;
        const bool ctor = method.name == ".ctor";
        const bool clone = method.name == "Clone";
        const bool narrow = method.name == "get_MajorRevision" || method.name == "get_MinorRevision";
        require((record || (body == Entry && clone)) && (body == Entry || ctor), "invalid record constructor");
        const auto clone_flags = receiver.kind == Kind::Delegate ? 0x1c6 : 0x1e6;
        require(method.flags == (ctor ? body == Copy ? 0x1881 : 0x1886 : clone ? clone_flags : 0x886) &&
                sig.size == (body == Copy ? 6u : 3u) && data[0] == 0x20 && data[1] == method.parameter_count &&
                data[2] == (ctor ? 1 : clone ? 0x1c : narrow ? 6 : 8), "invalid record signature");
        if (body == Copy) {
            const auto coded = (owner & 0xffffffu) << 2;
            require(data[3] == 0x12 && coded >= 128 && coded < 0x4000 &&
                    data[4] == (0x80u | (coded >> 8)) && data[5] == (coded & 255u),
                    "copy constructor requires declaring class");
        }
        const auto header = core.pe.method_body(method.rva, t.offset(6, rid, 0),
                                                {t.count(1), t.count(2), t.count(27)});
        require(!method.has_sections && !header.has_sections && !method.local_count &&
                !method.local_signature && !header.local_signature && method.il_size && method.il_size <= 128 &&
                header.il.offset == method.il_offset && header.il.size == method.il_size &&
                header.max_stack == method.max_stack && method.max_stack <= 8, "invalid record body");
        auto& fn = bodies_[body];
        require(!fn.method, "duplicate record constructor edge");
        fn.method = &method;
        fn.owner = declaring;
        fn.origin = &core.image;
        fn.signature.instance = true;
        if (!ctor) fn.signature.result = {clone ? Kind::Object : Kind::I32};
        if (body == Copy) fn.signature.parameters.push_back(receiver);
        decode(core, fn);
        bytes_ += method.il_size;
    };
    bind(Entry, token);
    for (const auto& fn : bodies_) {
        for (const auto& ins : fn.code) {
            require(!ins.constraint && !ins.tail && !ins.read_only && !ins.alignment && !ins.is_volatile,
                    "unsupported record prefix");
            if (ins.op == 0x73) bind(Copy, ins.operand);
            if (ins.op == 0x28 && memberwise) {
                require(!memberwise_ && ins.operand >> 24 == 6 && (ins.operand & 0xffffffu) &&
                        (ins.operand & 0xffffffu) <= core.image.methods.size(), "invalid object service operand");
                const auto& child = core.image.methods.at((ins.operand & 0xffffffu) - 1);
                require(child.token == ins.operand && core.owners.at(child.token) == core.classes.at(owner).base &&
                        child.type == "System.Object" && child.name == "MemberwiseClone" &&
                        child.flags == 0x85 && !child.impl_flags && child.signature_size == 3 &&
                        core.image.bytes.at(child.signature_offset) == 0x20 &&
                        !core.image.bytes.at(child.signature_offset + 1) &&
                        core.image.bytes.at(child.signature_offset + 2) == 0x1c, "invalid object service target");
                memberwise_ = &child;
            } else if (ins.op == 0x28) bind(Base, ins.operand);
        }
    }
    require(memberwise == (memberwise_ != nullptr), "missing object copy service");
    uint64_t budget = bytes_;
    Activation{*this, nullptr, budget, nullptr}.run(Entry, 0, 3);
}

Number LinkedRecord::execute(AppDomainState& domain, uint32_t receiver, uint64_t& budget,
                             uint32_t depth, Trace* trace, const Memberwise& memberwise) const {
    if (trace) trace->count = 0;
    if (interface_call() || (constructs() ? receiver != 0 :
        !receiver || (receiver_.kind == Kind::AppDomain && !domain.version_handle(receiver))))
        throw StorageError{3, "wrong record receiver"};
    Activation activation{*this, &domain, budget, trace, &memberwise};
    const auto result = activation.run(record_il::Entry, receiver, depth);
    if (result.tag == record_il::Tag::Source) return {receiver_.kind, result.bits};
    if (result.tag == record_il::Tag::MemberwiseResult) return activation.service_result;
    if (result.tag == record_il::Tag::Integer) return {Kind::I32, result.bits};
    return {Kind::AppDomain, domain.add_version(activation.payload)};
}

}  // namespace novaclr::vm::typed
