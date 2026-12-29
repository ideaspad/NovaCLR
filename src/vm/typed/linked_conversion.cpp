#include "vm/typed/linked_conversion.h"

#include "metadata/type_spec.h"
#include "vm/typed/numbers.h"
#include "vm/typed/static_interface_target.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <initializer_list>
#include <map>
#include <string_view>
#include <utility>
#include <vector>

#ifdef NOVACLR_BCL_AUDIT
extern "C" void priority_linked(const uint8_t*, uint32_t, uint32_t, uint32_t, const uint8_t*,
                                uint32_t, const char*, const char*, const char*);
#endif

namespace novaclr::vm::typed {
namespace {

using E = metadata::ElementType;
using metadata::MethodSignatureReader;
constexpr uint32_t rid_mask = 0x00ffffff;
constexpr uint32_t stack_limit = 8;
constexpr uint32_t body_limit = 256;
constexpr uint32_t helper_limit = 768;
constexpr uint32_t local_limit = 12;
constexpr uint32_t probe_limit = 8192;

void require(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

bool system_type(const Module& core, uint32_t token, std::string_view name) {
    const auto it = core.classes.find(token);
    if (it == core.classes.end() || it->second.generic || it->second.enclosing) return false;
    const auto rid = token & rid_mask;
    return core.tables.string(core.tables.get(2, rid, 2)) == "System" &&
           core.tables.string(core.tables.get(2, rid, 1)) == name;
}

const Method& definition(const Module& core, uint32_t token) {
    const auto row = token & rid_mask;
    require((token >> 24) == 6 && row && row <= core.image.methods.size(), "conversion MethodDef required");
    const auto& method = core.image.methods[row - 1];
    require(method.token == token, "conversion MethodDef mismatch");
    return method;
}

// Recheck the physical MethodDef and CLI body against the supplied projection.
// No local row number, file offset or opcode sequence identifies an implementation.
uint32_t bind_body(const Module& core, Function& fn, const Method& method,
                   uint16_t flags, uint32_t parameters, const LinkedArguments& arguments = {}, bool helper = false) {
    const auto row = method.token & rid_mask;
    const auto& t = core.tables;
    const auto signature = t.blob(t.get(6, row, 4));
    // The interface default is static virtual with a body. Its exact
    // declaration, method binding and both scopes were checked by the resolver.
    const bool ordinary = arguments.declaring.empty();
    const bool constructor = flags == 0x1886 || flags == 0x1883 || flags == 0x1881;
    const bool managed = constructor ? (arguments.empty() && method.il_size && !method.impl_flags) :
        ordinary ? linked_static_body(method) :
        (method.il_size && !(method.impl_flags & ~0x0348u) && core.classes.at(core.owners.at(method.token)).is_interface);
    require(managed && method.flags == flags && method.parameter_count == parameters &&
            method.calling_convention == (constructor ? 0x20 : arguments.method.empty() ? 0 : 0x10) &&
            t.get(6, row, 0) == method.rva && t.get(6, row, 1) == method.impl_flags &&
            t.get(6, row, 2) == method.flags && t.string(t.get(6, row, 3)) == method.name &&
            signature.offset == method.signature_offset && signature.size == method.signature_size,
            "conversion method metadata mismatch");
    const auto body = core.pe.method_body(method.rva, t.offset(6, row, 0), {t.count(1), t.count(2), t.count(27)});
    require(!body.has_sections && !method.has_sections && body.il.offset == method.il_offset &&
            body.body.offset == method.body_offset && body.body.size == method.body_size &&
            body.il.size == method.il_size && body.il.size <= (helper ? helper_limit : body_limit) &&
            body.local_signature == method.local_signature && body.init_locals == method.init_locals &&
            body.max_stack == method.max_stack && method.max_stack <= stack_limit &&
            (constructor ? (!method.local_count && !method.local_signature) :
             helper ? method.local_count <= local_limit :
             method.local_count <= 1 && linked_locals(core, method, arguments.declaring, arguments.method, fn.locals)),
            "unsupported conversion frame");
    fn.method = &method;
    fn.origin = &core.image;
    fn.owner = core.owners.at(method.token);
    try {
        decode(core, fn);
    } catch (ir::Error& error) {
        error.image = &core.image;
        throw;
    }
    return fn.owner;
}

// Read the single instance field of RuntimeTypeHandle. The value never
// escapes this call tree, so a checked local TypeDef suffices for identity.
uint32_t handle_field(const Module& core, const MethodSignatureReader& reader, uint32_t owner,
                      uint32_t result_type) {
    const auto row = owner & rid_mask;
    const auto& t = core.tables;
    const auto field = t.get(2, row, 4);
    const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
    require(system_type(core, owner, "RuntimeTypeHandle") &&
            system_type(core, core.classes.at(owner).base, "ValueType") &&
            core.classes.at(owner).attributes == 0x100109 && end == field + 1 &&
            t.get(4, field, 0) == 3 && t.string(t.get(4, field, 1)) == "m_type",
            "unsupported RuntimeTypeHandle layout");
    const auto token = 0x04000000u | field;
    const auto type = reader.read_field(token).type;
    require(core.owners.at(token) == owner && type.kind == E::Class &&
            system_type(core, type.type_token, "RuntimeType"), "invalid runtime type field");
    // The field holds a RuntimeType, the managed method returns Type.
    // Accept only a local inheritance path to the exact signature owner.
    uint32_t current = type.type_token;
    for (unsigned depth = 0; depth < 64; ++depth) {
        const auto found = core.classes.find(current);
        if (found == core.classes.end() || found->second.generic || found->second.is_interface) break;
        if (found->second.base == result_type) return token;
        current = found->second.base;
    }
    throw metadata::ParseError{5, type.file_offset, "incompatible RuntimeType base"};
}

bool integer_tag(uint32_t tag) {
    return (tag >= 3 && tag <= 11) || tag == 24 || tag == 25;
}

bool scalar_tag(uint32_t tag) {
    return integer_tag(tag) || tag == 12 || tag == 13;
}

Kind width(uint32_t tag) {
    if (tag == static_cast<uint8_t>(E::ValueType)) return Kind::HalfBits;
    if (tag == 12) return Kind::F32;
    if (tag == 13) return Kind::F64;
    if (tag == 24 || tag == 25) return sizeof(void*) == 8 ? Kind::I64 : Kind::I32;
    return tag == 10 || tag == 11 ? Kind::I64 : Kind::I32;
}

bool store_matches(uint32_t op, uint32_t tag) {
    switch (op) {
    case 0x52: return tag == 4 || tag == 5;
    case 0x53: return tag == 3 || tag == 6 || tag == 7;
    case 0x54: return tag == 8 || tag == 9;
    case 0x55: return tag == 10 || tag == 11;
    case 0x56: return tag == 12;
    case 0x57: return tag == 13;
    case 0xdf: return tag == 24 || tag == 25;
    default: return false;
    }
}

#include "vm/typed/linked_conversion_unary.inc"
#include "vm/typed/linked_conversion_wide.inc"

// A validated enum and Half both carry the VALUETYPE tag. Use the
// projected frame kind for storage, preserving the original tag for binding.
uint8_t conversion_parameter(const LinkedSignature& slots, size_t index) {
    if (index >= slots.parameters.size()) return 0;
    const auto tag = slots.parameters[index];
    return tag == value_tag && slots.signature.parameters[index] == Type{Kind::I32} ?
        static_cast<uint8_t>(E::I4) : tag;
}

metadata::TypeNode scalar_node(E kind) {
    require(scalar_tag(static_cast<uint8_t>(kind)), "expected primitive conversion argument");
    metadata::TypeNode result;
    result.kind = kind;
    return result;
}

}  // namespace

void LinkedWideLayout::layout(const Module& core, uint32_t type) {
    owner = type;
    const auto& t = core.tables;
    const auto rid = owner & rid_mask;
    const auto& cls = core.classes.at(owner);
    require(cls.attributes == 0x100109 && system_type(core, cls.base, "ValueType") &&
            (system_type(core, owner, "Int128") || system_type(core, owner, "UInt128")),
            "invalid wide conversion owner");
    kind = system_type(core, owner, "Int128") ? Kind::Int128Bits : Kind::UInt128Bits;
    const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    for (auto i = t.get(2, rid, 4); i < end; ++i) {
        const auto flags = t.get(4, i, 0);
        if (flags & 0x10) continue;
        const auto field = 0x04000000u | i;
        const auto name = t.string(t.get(4, i, 1));
        require(flags == 0x21 && core.owners.at(field) == owner &&
                MethodSignatureReader(core.pe, t).read_field(field).type.kind == E::U8,
                "invalid wide conversion field");
        if (name == "_lower" && !low && !high) low = field;
        else if (name == "_upper" && low && !high) high = field;
        else require(false, "unexpected wide conversion layout");
    }
    require(low && high, "incomplete wide conversion layout");
    for (uint32_t i = 1; i <= t.count(15); ++i) {
        if (t.get(15, i, 2) != rid) continue;
        require(!t.get(15, i, 0) && (!t.get(15, i, 1) || t.get(15, i, 1) == 16),
                "unexpected wide conversion packing");
    }
    for (uint32_t i = 1; i <= t.count(16); ++i) {
        const auto field = t.get(16, i, 1);
        require(field != (low & rid_mask) && field != (high & rid_mask), "explicit wide field offset");
    }
}


LinkedInt128Fields linked_int128_fields(const Module& module, uint32_t owner) {
    // Use exactly the conversion graph's System.Int128 layout checks:
    // field order, visibility, initonly, unsigned words, packing and offsets.
    if (!system_type(module, owner, "Int128")) return {};
    LinkedWideLayout value;
    value.layout(module, owner);
    return {value.low, value.high};
}

struct LinkedConversion::Helpers {
    struct Helper {
        LinkedFunction body;
        std::array<uint8_t, local_limit> locals{};
        uint32_t variable = 0;
    };

    NumericConversionTargets calls;
    LinkedTarget entry;
    ConversionOperators operators;
    WideConversions wide;
    Helper from, to;
    Function getter, forward;
    bool value_branches;
    uint8_t input, output;
    uint32_t source_type, destination_type;
    std::map<uint32_t, std::shared_ptr<const LinkedGraph>> decimal_operators;
    std::unique_ptr<Function> integer_wrapper;
    const ConversionUnary* direct = nullptr;
    uint32_t integer_call = 0, integer_receiver = 0;

    // Half.ConvertToInteger[Native]<T> forwards to a constrained method on
    // T. Resolve its actual MethodSpec and require the selected body to be
    // the same closed CreateSaturating graph that consumes this Half.
    void bind_integer_wrapper(const Module& core, const Method& wrapper, const BindOperator& bind_operator) {
        require(operators.half && integer_tag(output) && core.owners.at(wrapper.token) == operators.half &&
                (wrapper.name == "ConvertToInteger" || wrapper.name == "ConvertToIntegerNative") &&
                !wrapper.local_count && !wrapper.local_signature,
                "invalid Half integer conversion");
        const auto destination = scalar_node(static_cast<E>(output));
        metadata::validate_generic_method_constraints(core.pe, core.tables, wrapper.token, {}, {destination});
        const auto sig = MethodSignatureReader(core.pe, core.tables).read(wrapper.token);
        const auto& nodes = sig.signature.children;
        require(sig.generic_arity == 1 && nodes.size() == 2 && nodes[0].kind == E::MethodVar && !nodes[0].variable &&
                nodes[1].kind == E::ValueType && nodes[1].type_token == operators.half, "wrong Half conversion slots");
        const auto scope = metadata::method_definition_scope(core.tables, wrapper.token);
        integer_wrapper = std::make_unique<Function>();
        bind_body(core, *integer_wrapper, wrapper, 0x96, 1, {{}, {output}}, true);
        for (const auto& ins : integer_wrapper->code) {
            if (ins.op == 0 || ins.op == 0x02 || ins.op == 0x2a) continue;
            require(!integer_call && ins.op == 0x28 && ins.constraint >> 24 == 27 && ins.operand >> 24 == 43,
                    "unexpected Half integer call");
            const auto receiver = metadata::read_type_spec(core.pe, core.tables, ins.constraint, scope);
            require(receiver.type.kind == E::MethodVar && !receiver.type.variable,
                    "wrong integer conversion receiver");
            auto closed = metadata::close_method_spec(core.pe, core.tables, ins.operand, {}, {destination});
            require(closed.origin.token == ins.operand && closed.origin.mvid == core.image.mvid &&
                    closed.declaring_type == closed.referenced_type && closed.declaring_type >> 24 == 2,
                    "foreign Half integer declaration");
            // A local closure has no external target identity. Its MethodDef
            // and its originating MethodSpec belong to this very image.
            closed.target_mvid = core.image.mvid;
            closed.target_assembly = core.image.assembly_identity;
            const auto& declaration = definition(core, closed.method_token);
            require(declaration.type == "System.Numerics.INumberBase`1" && declaration.name == "CreateSaturating" &&
                    closed.declaring_arguments.size() == 1 &&
                    closed.declaring_arguments.front().kind == destination.kind &&
                    closed.arguments.size() == 1 && closed.arguments.front().kind == E::ValueType &&
                    closed.arguments.front().type_token == operators.half &&
                    &numeric_interface_target(core, closed, destination) == calls.entry,
                    "wrong Half integer dispatch");
            integer_receiver = ins.constraint;
            integer_call = ins.operand;
        }
        require(integer_call, "missing Half integer call");
        if (output >= static_cast<uint8_t>(E::Char) && output <= static_cast<uint8_t>(E::U2)) {
            operators.bind_limits(core, from.body.function, output, bind_operator);
            operators.bind_limits(core, to.body.function, output, bind_operator);
        }
    }

    bool named_result() const noexcept { return output == value_tag; }
    bool half_result() const noexcept { return named_result() && operators.half; }
    bool decimal() const noexcept { return named_result() && !wide.owner && !operators.half; }
    Kind result_kind() const noexcept { return wide.owner ? wide.kind : half_result() ? Kind::HalfBits : Kind::Decimal; }

    // Direct MemberRefs do not pass through Create* or a generic helper.
    // Retain the exact operator body in the same immutable dependency map.
    Helpers(const Module& core, const LinkedTarget& target, const LinkedSignature& slots, const BindOperator& bind)
        : value_branches(false), input(0), output(value_tag), source_type(0), destination_type(0) {
        require(linked_core_module(core) && target.image == &core.image && target.method && !target.inherited &&
                target.arguments.empty() && &definition(core, target.method->token) == target.method &&
                bind && slots.result == value_tag && !slots.parameters.empty(), "invalid Half operator");
        const auto& method = *target.method;
        destination_type = core.owners.at(method.token);
        operators.layout(core, destination_type);
        const auto* data = core.image.bytes.data() + method.signature_offset;
        LinkedSignature actual;
        require(linked_half_result(method.type, method.name, {data, data + method.signature_size}, actual)
                    == destination_type && actual.parameters == slots.parameters &&
                actual.signature.parameters == slots.signature.parameters &&
                slots.signature.result == Type{Kind::HalfBits} && !slots.signature.instance,
                "wrong Half operator signature");
        operators.prepare(core, method, bind);
        direct = operators.find(method.token);
        input = slots.parameters.front();
        require(direct && direct->complete && direct->input == input && direct->output == value_tag &&
                direct->second == conversion_parameter(slots, 1) && direct->third == conversion_parameter(slots, 2),
                "wrong Half operator frame");
    }

    Helpers(const Module& core, const metadata::TypeNode& source, E destination, IntegerConversionMode mode)
        : Helpers(core, source, scalar_node(destination), mode, {}) {}

    Helpers(const Module& core, const metadata::TypeNode& source, const metadata::TypeNode& destination,
            IntegerConversionMode mode, const BindOperator& bind_operator)
        : calls(numeric_conversion_targets(core, source, destination, mode)),
          value_branches(mode != IntegerConversionMode::Checked),
          input(static_cast<uint8_t>(source.kind)), output(static_cast<uint8_t>(destination.kind)),
          source_type(calls.source_type), destination_type(calls.destination_type) {
        if (input == value_tag) operators.layout(core, source_type);
        if (named_result() && system_type(core, destination_type, "Half")) {
            require(scalar_tag(input) && bind_operator && !calls.default_entry &&
                    destination.type_token == destination_type, "invalid Half conversion result");
            operators.layout(core, destination_type);
        } else if (named_result()) {
            require(integer_tag(input) && !calls.default_entry && destination.type_token == destination_type,
                    "invalid named conversion");
            if (system_type(core, destination_type, "Decimal")) {
                require(bool(bind_operator), "missing Decimal operator binding");
            } else {
                wide.layout(core, destination_type);
            }
        }
        require((scalar_tag(input) || operators.half) && (scalar_tag(output) || named_result()) &&
                (input == output) == (source_type == destination_type) && calls.from_operand != calls.to_operand &&
                core.owners.at(calls.to->token) == source_type && core.owners.at(calls.from->token) == destination_type,
                "unsupported checked conversion targets");
        entry = {calls.image, calls.entry, {{}, {input}}};
        if (calls.default_entry) entry.arguments.declaring.push_back(output);
        bind(core, calls.from, from, input);
        if (calls.to_helper) {
            // A named result has no primitive local projection. The
            // forwarding MethodSpec was closed against its real TypeDef.
            bind_body(core, forward, *calls.to, 0x91, 2, {{}, {output}}, half_result());
            require(!forward.method->local_count && !forward.method->local_signature,
                    "unexpected conversion forwarding locals");
            bind(core, calls.to_helper, to, output);
        } else {
            bind(core, calls.to, to, output);
        }
        if (operators.half) {
            operators.bind(core, from.body.function, input, output, bind_operator);
            operators.bind(core, to.body.function, input, output, bind_operator);
        }
        if (wide.owner) {
            wide.bind(core, from.body.function, input);
            wide.bind(core, to.body.function, input);
            require(wide.constructor, "missing wide conversion constructor");
        }
        if (decimal()) {
            for (const auto* frame : {&from, &to}) {
                for (const auto& ins : frame->body.function.code) {
                    if (ins.op != 0x28 || ins.operand >> 24 != 6 || decimal_operators.count(ins.operand)) continue;
                    const auto& method = definition(core, ins.operand);
                    if (core.owners.at(method.token) != destination_type || method.name != "op_Implicit") continue;
                    require(method.flags == 0x896 && decimal_operators.size() < 16,
                            "unsupported Decimal operator declaration");
                    auto graph = bind_operator(method);
                    require(graph && graph->root().module == &core && graph->root().function.method == &method &&
                            linked_decimal_family(method.type, method.name, graph->root().slots),
                            "wrong Decimal operator graph");
                    decimal_operators.emplace(ins.operand, std::move(graph));
                }
            }
        }
        // The bound helper may use a static property on the destination
        // instead of a literal limit. Resolve the actual call and its body.
        for (const auto& ins : to.body.function.code) {
            if (ins.op != 0x28 || (ins.operand >> 24) != 6) continue;
            const auto& method = definition(core, ins.operand);
            if (method.name != "get_MaxValue" || core.owners.at(method.token) != destination_type) continue;
            require(value_branches && system_type(core, destination_type, "IntPtr") &&
                    output == static_cast<uint8_t>(E::NativeInt), "unexpected conversion limit owner");
            if (getter.method) {
                require(getter.method == &method, "ambiguous conversion limit");
                continue;
            }
            bind_body(core, getter, method, 0x896, 0);
            const auto signature = metadata::MethodSignatureReader(core.pe, core.tables).read(method.token);
            require(!signature.generic_arity && signature.signature.children.size() == 1 &&
                    signature.signature.children.front().kind == E::NativeInt && !method.local_count,
                    "unexpected conversion limit signature");
        }
    }

    void bind(const Module& core, const Method* target, Helper& helper, uint8_t argument) const {
        const auto& method = *target;
        helper.body.module = &core;
        auto& fn = helper.body.function;
        bind_body(core, fn, method, 0x91, 2, {{}, {argument}}, true);
        const auto& t = core.tables;
        require(method.local_count && method.local_signature >> 24 == 17, "missing conversion helper locals");
        const auto sig = t.blob(t.get(17, method.local_signature & rid_mask, 0));
        const auto slots = metadata::decode_local_signature_tree(core.image.bytes.data() + sig.offset,
            sig.size, sig.offset, {t.count(2), t.count(1), 0, 1});
        require(slots.size() == method.local_count, "conversion helper local count");
        // Other numeric families (Decimal, Half, etc.) have locals in the
        // same physical method. No value can enter an unprojected slot.
        for (size_t i = 0; i < slots.size(); ++i) {
            const auto tag = static_cast<uint8_t>(slots[i].kind);
            if (scalar_tag(tag) || (tag == value_tag &&
                ((operators.half && slots[i].type_token == operators.half) ||
                 (named_result() && slots[i].type_token == destination_type))))
                helper.locals[i] = tag;
        }
        for (const auto& ins : fn.code) {
            if (ins.op != 0xd0 && ins.op != 0x8c && ins.op != 0xa5 && ins.op != 0x81 && ins.op != 0xfe15) {
                continue;
            }
            if ((ins.operand >> 24) == 2 || ins.operand == helper.variable) continue;
            require((ins.operand >> 24) == 27 && !helper.variable, "unsupported helper type operand");
            const auto spec = metadata::read_type_spec(core.pe, t, ins.operand, {0, 1});
            require(spec.type.kind == E::MethodVar && !spec.type.variable, "wrong helper variable");
            helper.variable = ins.operand;
        }
        require(helper.variable, "missing helper variable");
    }

    uint32_t identity(Body body, uint32_t token) const {
        if (token == source_type || (body == ConvertFrom && token == from.variable)) return input;
        if (token == destination_type || (body == ConvertTo && token == to.variable)) return output;
        // Unrelated local TypeDefs still have distinct identities. Keep the
        // original token. The scalar transfer rules cannot box or load them.
        return token;
    }
};

// Type tests are fixed for a closure. Value comparisons depend on the
// payload, so probe every arm before publishing the plan. Only live execution
// uses the result of the numeric comparison to decide which arm to take.
struct LinkedConversion::Execution {
    const LinkedConversion& plan;
    const interp::Options* options;
    const Helpers* helpers;
    uint64_t steps = 0;
    const RunOperator* run_operator = nullptr;

    enum class Tag { Empty, Scalar, Handle, Address, Type, Box, Predicate, Output, Receiver, Exception };
    struct ProbeThrow {};
    struct Slot {
        Tag tag = Tag::Empty;
        uint64_t value = 0;
        uint32_t type = 0;
        uint64_t upper = 0;
    };
    // The only writable borrow is the root frame's result local. It never
    // escapes this bounded call tree, even on overflow or budget exhaustion.
    Slot result_local{};
    // Probe paths encode choices in order, least significant bit first.
    // Save the deepest unvisited right sibling during a depth-first walk.
    uint32_t path = 0, next_path = 0, bit = 1;

    const Function& function(Body body) const {
        if (body < Count) return plan.bodies_[body];
        if (body == LimitGetter) return helpers->getter;
        if (body == IntegerWrapper) return *helpers->integer_wrapper;
        if (body == ForwardTo) return helpers->forward;
        return body == ConvertFrom ? helpers->from.body.function : helpers->to.body.function;
    }

    Slot start(uint8_t tag, uint64_t bits = 0, uint64_t right = 0, uint64_t last = 0) {
        const Slot first{Tag::Scalar, linked_narrow(tag, bits), tag};
        if (helpers && helpers->direct) {
            const auto* op = helpers->direct;
            const auto second = op->second ? Slot{Tag::Scalar, right, op->second} : Slot{};
            const auto third = op->third ? Slot{Tag::Scalar, last, op->third} : Slot{};
            return run(Unary, first, second, third, 1, op);
        }
        return run(helpers && helpers->integer_wrapper ? IntegerWrapper : Entry, first, {}, {});
    }

    Slot run(Body body, Slot first, Slot second, Slot third, uint32_t depth = 1,
             const ConversionUnary* unary = nullptr) {
        const auto& fn = unary ? unary->linked.function : function(body);
        const auto& method = *fn.method;
        const bool helper = body == ConvertFrom || body == ConvertTo;
        const auto* wide = helpers && helpers->wide.owner ? &helpers->wide : nullptr;
        const bool half_body = helpers && (helpers->half_result() || helpers->integer_wrapper);
        const bool half_ctor = unary && unary->constructor;
        const bool constructor = half_ctor || (unary && wide && method.token == wide->constructor);
        const bool overflow = unary && wide && method.token == wide->overflow;
        Slot constructed{};
        uint32_t assigned = 0;
        uint32_t il = 0;
        const auto reject = [&](int32_t status, const char* reason) {
            throw ir::Error{status, method.token, il, reason, fn.origin};
        };
        if (options && depth > options->max_depth) reject(7, "conversion depth limit");
        std::array<Slot, stack_limit> stack{};
        std::array<Slot, local_limit> locals{};
        size_t height = 0;
        const auto push = [&](Slot value) {
            if (value.tag == Tag::Empty || height >= method.max_stack) reject(3, "invalid conversion stack");
            stack[height++] = value;
        };
        const auto pop = [&](Tag tag) {
            if (!height || stack[height - 1].tag != tag) reject(3, "unexpected conversion operand");
            return stack[--height];
        };
        const auto local_tag = [&](uint32_t index) {
            if (body == Entry && !index) return fn.storage.front();
            if (unary && index < method.local_count) return unary->locals.at(index);
            if (!helper || index >= method.local_count) reject(3, "invalid conversion local");
            const auto& frame = body == ConvertFrom ? helpers->from : helpers->to;
            const auto tag = frame.locals.at(index);
            if (!tag || tag != (body == ConvertFrom ? helpers->input : helpers->output)) {
                reject(5, "wrong conversion local type");
            }
            return tag;
        };
        const auto store = [&](uint8_t tag, Slot value) {
            // A named slot holds two words, a Decimal handle or the exact Half payload.
            if (helpers && (helpers->named_result() || helpers->operators.half) && tag == value_tag) {
                const auto limit = helpers->operators.half ? UINT16_MAX : UINT32_MAX;
                if (value.type != tag || (!wide && (value.value > limit || value.upper)))
                    reject(3, "wrong value conversion storage");
                return value;
            }
            if (width(value.type) != width(tag)) reject(3, "wrong conversion store width");
            return Slot{Tag::Scalar, linked_narrow(tag, value.value), tag};
        };
        const auto number_slot = [](Number number) {
            const auto tag = number.kind == Kind::I32 ? E::I4 : number.kind == Kind::I64 ? E::I8 :
                             number.kind == Kind::F32 ? E::R4 : E::R8;
            return Slot{Tag::Scalar, number.bits, static_cast<uint8_t>(tag)};
        };
        const auto choose = [&](bool take) {
            if (options) return take;
            // Half rounding and the construction of narrow saturation limits
            // may need up to eight branching decisions across helper calls.
            const bool nested = half_body && (helpers->input == static_cast<uint8_t>(E::R8) ||
                                              helpers->integer_wrapper);
            if (bit >= (nested ? 256u : 16u)) reject(7, "conversion branch probe limit");
            const bool probe = (path & bit) != 0;
            if (!probe) next_path = (path & (bit - 1)) | bit;
            bit <<= 1;
            return probe;
        };
        if (options && options->on_enter) options->on_enter(options->user, method, depth);
        uint32_t pc = 0;
        while (pc < fn.code.size()) {
            const auto& ins = fn.code[pc++];
            il = ins.il;
            if (steps >= (options ? options->budget : probe_limit)) reject(7, "conversion instruction budget");
            ++steps;
            if ((ins.constraint && ((body != Entry && body != IntegerWrapper) || !helpers || ins.op != 0x28)) ||
                ins.tail || ins.read_only || ins.alignment || ins.is_volatile) {
                reject(5, "unsupported conversion prefix");
            }
            const auto branch = [&](bool take) {
                if (ins.target < pc) reject(5, "unsupported conversion backedge");
                if (take) pc = ins.target;
            };
            const auto identity = [&]() -> uint32_t {
                if (helper) return helpers->identity(body, ins.operand);
                if (body != Entry || (ins.operand != plan.scalar_ && ins.operand != plan.variable_)) {
                    reject(5, "invalid conversion type operand");
                }
                return fn.storage[ins.operand == plan.variable_ ? 1 : 0];
            };
            switch (ins.op) {
            case 0x00: break;
            case 0x02:
                if (constructor) push({Tag::Receiver, 0, fn.owner});
                else push(first);
                break;
            case 0x03: push(constructor ? first : second); break;
            case 0x04: push(constructor ? second : third); break;
            case 0x05:
                if (!half_ctor) reject(3, "unexpected fourth conversion argument");
                push(third);
                break;
            case 0x10: {
                if (!unary || constructor || !half_body || ins.operand >= method.parameter_count ||
                    ins.operand >= 3) reject(5, "invalid conversion argument store");
                auto& slot = ins.operand == 0 ? first : ins.operand == 1 ? second : third;
                slot = store(static_cast<uint8_t>(slot.type), pop(Tag::Scalar));
                break;
            }
            case 0x7d: {
                if (half_ctor) {
                    if (ins.operand != helpers->operators.field || assigned)
                        reject(5, "invalid Half constructor store");
                    const auto value = store(static_cast<uint8_t>(E::U2), pop(Tag::Scalar));
                    if (pop(Tag::Receiver).type != helpers->operators.half)
                        reject(3, "wrong Half constructor receiver");
                    constructed.value = value.value;
                    assigned = 1;
                    break;
                }
                if (!constructor || (ins.operand != wide->low && ins.operand != wide->high))
                    reject(3, "invalid wide constructor field");
                const auto word = pop(Tag::Scalar);
                pop(Tag::Receiver);
                if (word.type != static_cast<uint8_t>(E::I8) && word.type != static_cast<uint8_t>(E::U8))
                    reject(3, "invalid wide constructor storage");
                const bool high = ins.operand == wide->high;
                (high ? constructed.upper : constructed.value) = word.value;
                assigned |= high ? 2u : 1u;
                break;
            }
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                local_tag(ins.operand);
                push(body == Entry ? result_local : locals[ins.operand]);
                break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: {
                const auto tag = local_tag(ins.operand);
                auto& slot = body == Entry ? result_local : locals[ins.operand];
                slot = store(tag, pop(Tag::Scalar));
                break;
            }
            case 0x12:
                if (!helpers || body != Entry || ins.operand) reject(5, "invalid conversion output");
                push({Tag::Output, 0, helpers->output});
                break;
            case 0x0f:
                if (ins.operand || first.tag != Tag::Handle) reject(3, "invalid handle argument");
                push({Tag::Address, 0, first.type});
                break;
            case 0x7b:
                if (unary) {
                    const auto value = pop(Tag::Scalar);
                    if (ins.operand != helpers->operators.field || value.type != value_tag)
                        reject(3, "wrong conversion value field");
                    push({Tag::Scalar, value.value, static_cast<uint8_t>(E::U2)});
                    break;
                }
                if (ins.operand != plan.field_) reject(5, "unexpected conversion field");
                push({Tag::Type, 0, pop(Tag::Address).type});
                break;
            case 0x16: case 0x17:
                push({body == Equality ? Tag::Predicate : Tag::Scalar, ins.operand,
                      unary ? static_cast<uint32_t>(E::I4) : 0u});
                break;
            case 0x22: case 0x23: {
                const auto tag = static_cast<uint8_t>(ins.op == 0x22 ? E::R4 : E::R8);
                // The unsuccessful TryConvertFrom path initializes its out
                // slot with a literal zero of the destination's exact type.
                if (unary ? constructor || !half_body || ins.op != 0x22 :
                    !helper || (tag != helpers->input && tag != helpers->output))
                    reject(5, "unexpected floating literal");
                push({Tag::Scalar, ins.wide, tag});
                break;
            }
            case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                if (!unary || !half_body) reject(5, "unexpected conversion literal");
                [[fallthrough]];
            case 0x15: case 0x1f: case 0x20: case 0x21:
                if (!helper && !unary && body != LimitGetter) reject(5, "unexpected conversion literal");
                if (ins.op == 0x21) push({Tag::Scalar, ins.wide, static_cast<uint8_t>(E::I8)});
                else push({Tag::Scalar, ins.operand, static_cast<uint8_t>(E::I4)});
                break;
            case 0xd0: push({Tag::Handle, 0, identity()}); break;
            case 0x8c: {
                const auto type = identity();
                const auto value = pop(Tag::Scalar);
                const bool named = helpers && (helpers->operators.half || helpers->named_result()) && type == value_tag;
                if ((!scalar_tag(type) && !named) || (value.type ? value.type != type : width(type) != Kind::I32)) {
                    reject(3, "unexpected conversion box type");
                }
                const auto tag = static_cast<uint8_t>(type);
                push({Tag::Box, named && helpers->named_result() ? value.value : linked_narrow(tag, value.value),
                      tag, value.upper});
                break;
            }
            case 0xa5: {
                const auto box = pop(Tag::Box);
                if (box.type != identity()) reject(3, "conversion box identity mismatch");
                push({Tag::Scalar, box.value, box.type, box.upper});
                break;
            }
            case 0x75:
                // Only RuntimeType instances enter Type.op_Equality. The
                // isinst operand was checked against m_type at binding.
                if (body != Equality || !helpers) reject(5, "unsupported conversion type test");
                push(pop(Tag::Type));
                break;
            case 0x2b: case 0x38: branch(true); break;
            case 0x2c: case 0x39: case 0x2d: case 0x3a: {
                if (unary) {
                    const auto test = pop(Tag::Scalar);
                    if (width(test.type) != Kind::I32 && !(half_body && width(test.type) == Kind::I64))
                        reject(3, "invalid operator branch operand");
                    branch(choose((ins.op == 0x2d || ins.op == 0x3a) == (test.value != 0)));
                    break;
                }
                const bool truth = body == Equality ? pop(Tag::Type).type != 0 : pop(Tag::Predicate).value != 0;
                branch((ins.op == 0x2d || ins.op == 0x3a) == truth);
                break;
            }
            case 0x33: case 0x40:
                if (!unary) {
                    const auto right = pop(Tag::Type);
                    branch(pop(Tag::Type).type != right.type);
                    break;
                }
                [[fallthrough]];
            case 0x2e: case 0x30: case 0x32: case 0x37:
                if (!unary || !half_body) reject(5, "unexpected rounding comparison");
                [[fallthrough]];
            case 0x2f: case 0x31: case 0x34: {
                if (!(unary && (wide || half_body)) && (!helper || !helpers->value_branches))
                    reject(5, "unexpected numeric branch");
                const auto right = pop(Tag::Scalar);
                const auto left = pop(Tag::Scalar);
                try {
                    const auto test = numeric_binary(ins.op, {width(left.type), left.value},
                                                     {width(right.type), right.value});
                    branch(choose(test.bits != 0));
                } catch (const StorageError& error) {
                    reject(error.status, error.reason);
                }
                break;
            }
            case 0x25: {
                if (!unary) reject(5, "unexpected conversion dup");
                const auto value = pop(Tag::Scalar);
                push(value);
                push(value);
                break;
            }
            case 0x5a: case 0x5b: case 0x5d:
                if (!unary || unary != helpers->direct || !unary->second)
                    reject(5, "unexpected Half arithmetic");
                [[fallthrough]];
            case 0x58: case 0x59: case 0x5f: case 0x60: case 0x61: case 0x62:
            case 0x63: case 0x64: case 0xfe01: case 0xfe03: {
                if (!unary) reject(5, "unexpected conversion arithmetic");
                const auto right = pop(Tag::Scalar);
                const auto left = pop(Tag::Scalar);
                if (unary == helpers->direct && !unary->math && unary->input == value_tag &&
                    (left.type != static_cast<uint8_t>(E::R4) || right.type != static_cast<uint8_t>(E::R4)))
                    reject(3, "wrong Half arithmetic operands");
                try {
                    push(number_slot(numeric_binary(ins.op, {width(left.type), left.value},
                                                    {width(right.type), right.value})));
                } catch (const StorageError& error) {
                    reject(error.status, error.reason);
                }
                break;
            }
            case 0x65: case 0x66:
                if (!unary || !half_body) reject(5, "unexpected conversion unary operation");
                [[fallthrough]];
            case 0x6b: case 0x6c: case 0x76:
            case 0x67: case 0x68: case 0x69: case 0x6d: case 0xd1: case 0xd2:
            case 0x6a: case 0x6e: case 0xd3: case 0xe0: case 0xd4: case 0xd5:
            case 0x82: case 0x83: case 0x84: case 0x85: case 0x86:
            case 0x87: case 0x88: case 0x89: case 0x8a: case 0x8b:
            case 0xb3: case 0xb4: case 0xb5: case 0xb6: case 0xb7: case 0xb8: case 0xb9: case 0xba: {
                if (!helper && !unary && !(body == LimitGetter && ins.op == 0xd3))
                    reject(5, "unexpected numeric conversion");
                const auto value = pop(Tag::Scalar);
                try {
                    const Number input{width(value.type), value.value};
                    const auto number = ins.op == 0x76
                        ? numeric_unsigned_float(input, pc < fn.code.size() ? fn.code[pc].op : 0)
                        : numeric_unary(ins.op, input);
                    push(number_slot(number));
                } catch (const StorageError& error) {
#ifdef NOVACLR_BCL_AUDIT
                    if (options && error.status == 6) {
                        const auto* hash = fn.origin->sha256.data();
                        priority_linked(hash, method.token, il, 0, hash, method.token,
                                        method.type.c_str(), method.name.c_str(), "throw");
                    }
#endif
                    reject(error.status, error.reason);
                }
                break;
            }
            case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
            case 0xdf: case 0x81: case 0xfe15: {
                if (!helper) reject(5, "unexpected conversion write");
                const auto tag = helpers->output;
                const bool object = ins.op == 0x81 || ins.op == 0xfe15;
                if (object ? identity() != tag : !store_matches(ins.op, tag)) {
                    reject(3, "wrong conversion output storage");
                }
                const auto value = ins.op == 0xfe15 ? Slot{Tag::Scalar, 0, tag} : pop(Tag::Scalar);
                if (pop(Tag::Output).type != tag) reject(3, "wrong conversion output address");
                result_local = store(tag, value);
                break;
            }
            case 0x7a: {
                if (!overflow || height != 1 || pop(Tag::Exception).type != wide->exception->token)
                    reject(3, "invalid conversion throw");
                if (!options) throw ProbeThrow{};
#ifdef NOVACLR_BCL_AUDIT
                const auto* hash = fn.origin->sha256.data();
                priority_linked(hash, method.token, il, 0, hash, method.token,
                                method.type.c_str(), method.name.c_str(), "throw");
#endif
                reject(6, "System.OverflowException");
                break;
            }
            case 0x73: case 0x28: {
                if (ins.op == 0x73 && overflow) {
                    if (!wide->exception || ins.operand != wide->exception->token)
                        reject(3, "wrong conversion exception");
                    if (options && options->on_safepoint) {
                        const ir::Instruction call{ir::Op::Intrinsic, il, 0, 0, 0, ins.operand,
                                                   static_cast<uint32_t>(LinkedKind::Construct)};
                        options->on_safepoint(options->user, method, call, depth);
                    }
#ifdef NOVACLR_BCL_AUDIT
                    if (options) {
                        const auto* hash = fn.origin->sha256.data();
                        const auto& ctor = *wide->exception;
                        priority_linked(hash, method.token, il, ins.operand, hash, ctor.token,
                                        ctor.type.c_str(), ctor.name.c_str(), "service");
                    }
#endif
                    push({Tag::Exception, 0, ins.operand});
                    break;
                }
                if (ins.op == 0x73 && (!unary || (wide ? ins.operand != wide->constructor : !half_body)))
                    reject(5, "invalid conversion allocation");
                if (unary && unary->bit_cast && ins.operand == unary->bit_cast) {
                    const auto value = pop(Tag::Scalar);
                    if (value.type != unary->input) reject(3, "invalid conversion BitCast argument");
                    if (options && options->on_safepoint) {
                        const ir::Instruction call{ir::Op::Intrinsic, il, 0, 0, 1, ins.operand,
                                                   static_cast<uint32_t>(LinkedKind::BitCast)};
                        options->on_safepoint(options->user, method, call, depth);
                    }
                    push({Tag::Scalar, value.value, unary->output});
                    break;
                }
                if ((helper && (helpers->decimal() || helpers->integer_wrapper)) || (unary && half_body)) {
                    const auto& graphs = half_body ? helpers->operators.scalar_calls : helpers->decimal_operators;
                    const auto found = graphs.find(ins.operand);
                    if (found != graphs.end()) {
                        const auto& target = found->second->root();
                        OperatorArguments args{};
                        const auto& tags = target.slots.parameters;
                        if (ins.op != 0x28 || tags.empty() || tags.size() > args.size() ||
                            tags.size() != target.slots.signature.parameters.size())
                            reject(5, "invalid conversion operator graph");
                        for (size_t i = tags.size(); i; --i) {
                            const auto tag = conversion_parameter(target.slots, i - 1);
                            args[i - 1] = store(tag, pop(Tag::Scalar)).value;
                        }
                        uint64_t result = 0;
                        if (options) {
                            if (depth >= options->max_depth) reject(7, "conversion operator depth limit");
                            if (!run_operator || !*run_operator) reject(5, "missing conversion operator context");
                            const auto& caller = unary ? unary->linked :
                                body == ConvertFrom ? helpers->from.body : helpers->to.body;
                            result = (*run_operator)(caller, ins, target, args, depth, steps);
                        }
                        if (helper && helpers->integer_wrapper) {
                            if (target.slots.result != static_cast<uint8_t>(E::Boolean))
                                reject(5, "expected Half comparison");
                            push({Tag::Predicate, choose(result != 0)});
                        } else push({Tag::Scalar, result, target.slots.result});
                        break;
                    }
                }
                const auto* lower = (helper || unary) ?
                    (wide ? wide->find(ins.operand) : helpers->operators.find(ins.operand)) : nullptr;
                if (!wide && (ins.op == 0x73) != (lower && lower->constructor))
                    reject(5, "wrong Half constructor dispatch");
                if (wide && lower) {
                    if (unary) {
                        if (constructor || overflow || (ins.op == 0x73 ? ins.operand != wide->constructor :
                            ins.operand != wide->overflow))
                            reject(5, "unexpected wide conversion operator call");
                    } else if (ins.operand == wide->constructor || ins.operand == wide->overflow) {
                        reject(5, "unexpected wide conversion helper call");
                    }
                }
                Body index;
                uint32_t constraint = 0;
                if (lower) {
                    index = Unary;
                } else if (body == IntegerWrapper) {
                    if (ins.operand != helpers->integer_call) reject(5, "wrong Half integer target");
                    index = Entry;
                    constraint = helpers->integer_receiver;
                } else if (body == ForwardTo) {
                    if (ins.operand != helpers->calls.to_helper_operand) reject(5, "wrong forwarded call");
                    index = ConvertTo;
                } else if (body != Entry && !helper) {
                    reject(5, "unexpected nested conversion call");
                    break;
                } else if (ins.operand == function(FromHandle).method->token) index = FromHandle;
                else if (ins.operand == function(Equality).method->token) index = Equality;
                else if (body == ConvertTo && helpers->getter.method &&
                         ins.operand == helpers->getter.method->token) index = LimitGetter;
                else if (body == Entry && helpers && ins.operand == helpers->calls.from_operand) {
                    index = ConvertFrom;
                    if (helpers->calls.default_entry) constraint = plan.scalar_;
                } else if (body == Entry && helpers && ins.operand == helpers->calls.to_operand) {
                    index = helpers->forward.method ? ForwardTo : ConvertTo;
                    constraint = plan.variable_;
                } else {
                    reject(5, "unexpected conversion call");
                    break;
                }
                if (constraint != ins.constraint) reject(3, "wrong conversion call constraint");
                const auto& child = *(lower ? lower->linked.function : function(index)).method;
                Slot left, right, extra;
                if (lower) {
                    if (wide && ins.operand == wide->constructor) {
                        right = store(static_cast<uint8_t>(E::U8), pop(Tag::Scalar));
                        left = store(static_cast<uint8_t>(E::U8), pop(Tag::Scalar));
                    } else if (lower->input) {
                        if (lower->third) extra = store(lower->third, pop(Tag::Scalar));
                        if (lower->second) right = store(lower->second, pop(Tag::Scalar));
                        left = store(lower->input, pop(Tag::Scalar));
                    }
                } else if (index == Entry) {
                    left = store(helpers->input, pop(Tag::Scalar));
                } else if (index == FromHandle) left = pop(Tag::Handle);
                else if (index == Equality) {
                    right = pop(Tag::Type);
                    left = pop(Tag::Type);
                } else if (index != LimitGetter) {
                    right = pop(Tag::Output);
                    left = pop(Tag::Scalar);
                    if (left.type != helpers->input || right.type != helpers->output) {
                        reject(3, "wrong conversion arguments");
                    }
                    result_local = {};
                }
                if (options && depth >= options->max_depth) reject(7, "conversion depth limit");
                if (options) {
                    const ir::Instruction call{ir::Op::Call, il, 0, 0, child.parameter_count, index, ins.operand};
                    if (options->on_safepoint) options->on_safepoint(options->user, method, call, depth);
                    if (options->on_call) options->on_call(options->user, method, call, child);
                }
#ifdef NOVACLR_BCL_AUDIT
                const auto record = [&](const char* event) {
                    if (!options) return;
                    const auto* digest = fn.origin->sha256.data();
                    priority_linked(digest, method.token, il, ins.operand, digest, child.token,
                                    child.type.c_str(), child.name.c_str(), event);
                };
                record("enter");
                try {
#endif
                    push(run(index, left, right, extra, depth + 1, lower));
#ifdef NOVACLR_BCL_AUDIT
                    record("return");
                } catch (const ir::Error& error) {
                    if (error.status == 6) record("unwind");
                    throw;
                }
#endif
                break;
            }
            case 0x2a:
                if (constructor) {
                    if (height || assigned != (half_ctor ? 1u : 3u)) reject(3, "incomplete conversion result");
                    constructed.type = value_tag;
                    constructed.tag = Tag::Scalar;
                    return constructed;
                }
                if (overflow || height != 1) reject(3, "invalid conversion return stack");
                if (unary) return store(unary->output, pop(Tag::Scalar));
                if (helper) {
                    const auto value = pop(Tag::Scalar);
                    if (value.type || result_local.tag != Tag::Scalar) reject(3, "invalid conversion helper return");
                    return {Tag::Predicate, value.value};
                }
                if (body == ForwardTo) {
                    if (result_local.tag != Tag::Scalar) reject(3, "missing forwarded conversion output");
                    return pop(Tag::Predicate);
                }
                if (body == Entry) return store(fn.storage.front(), pop(Tag::Scalar));
                if (body == IntegerWrapper || body == LimitGetter) return store(helpers->output, pop(Tag::Scalar));
                return pop(body == FromHandle ? Tag::Type : Tag::Predicate);
            default: reject(5, "unsupported closed conversion opcode");
            }
        }
        throw ir::Error{3, method.token, il, "missing conversion return", fn.origin};
    }
};

LinkedConversion::LinkedConversion(const Module& core, const LinkedTarget& target)
    : LinkedConversion(core, target, nullptr) {}

LinkedConversion::LinkedConversion(const Module& core, const LinkedTarget& target, const Helpers* helpers) {
    if (helpers && helpers->direct) {
        probe(helpers, helpers->input);
        return;
    }
    const auto& args = target.arguments;
    require(target.image == &core.image && target.method && !target.inherited &&
            args.enum_types.empty() && args.method.size() == 1 && linked_core_module(core),
            "expected closed CoreLib scalar conversion");
    const auto tag = helpers ? helpers->output : args.method.front();
    const auto element = static_cast<E>(tag);
    const bool use_default = !args.declaring.empty();
    const bool value_result = helpers && helpers->named_result();
    require((helpers ? scalar_tag(tag) || value_result : integer_tag(tag)) &&
            (!use_default || (args.declaring.size() == 1 && args.declaring.front() == tag)), "unsupported conversion type");
    const auto& method = definition(core, target.method->token);
    require(&method == target.method, "unexpected conversion target");
    if (!helpers) validate_same_type_interface_target(core, target, element, "CreateChecked");

    auto& entry = bodies_[Entry];
    const auto flags = use_default ? 0xd6u : 0x96u;
    const auto named = value_result || (helpers && helpers->operators.half);
    const auto declaring = bind_body(core, entry, method, static_cast<uint16_t>(flags), 1, args, named);
    if (!use_default) {
        require(core.classes.at(declaring).attributes == (value_result && !helpers->decimal() ? 0x100109u : 0x102109u) &&
                system_type(core, core.classes.at(declaring).base, "ValueType"), "unexpected conversion owner");
        scalar_ = declaring;
    }

    const MethodSignatureReader reader(core.pe, core.tables);
    const auto signature = reader.read(method.token);
    const auto& slots = signature.signature.children;
    const auto* blob = core.image.bytes.data() + method.signature_offset;
    LinkedSignature closed;
    const auto result_type = use_default ? E::Var : element;
    require(signature.generic_arity == 1 && slots.size() == 2 && slots.front().kind == result_type &&
            !slots.front().variable && slots.back().kind == E::MethodVar && !slots.back().variable,
            "unsupported generic conversion signature");
    if (value_result) {
        require(declaring == helpers->destination_type && slots.front().type_token == declaring &&
                method.local_count == 1 && method.local_signature >> 24 == 17 && method.il_size <= body_limit &&
                (helpers->half_result() ? helpers->input == args.method.front() : integer_tag(args.method.front())),
                "invalid value conversion entry");
        const Type result{helpers->result_kind(), helpers->half_result() ? declaring : 0u};
        closed.signature = {result, {{width(args.method.front())}}, false};
        entry.locals.push_back(closed.signature.result);
    } else if (named) {
        require(args.method.front() == value_tag && method.local_count == 1 && method.local_signature >> 24 == 17 &&
                method.il_size <= body_limit, "invalid named conversion entry");
        closed.signature = {{width(tag)}, {{Kind::HalfBits, helpers->operators.half}}, false};
        entry.locals.push_back(closed.signature.result);
    } else {
        require(linked_signature(std::vector<uint8_t>(blob, blob + method.signature_size), args.declaring,
                                 args.method, false, closed) &&
                closed.result == tag && closed.parameters == args.method && entry.locals.size() == 1,
                "unsupported scalar conversion signature");
    }

    // linked_locals deliberately projects I8/U8/native to the same stack kind
    // on x64. Check the original local storage before permitting box/unbox.
    const auto scope = reader.method_scope(method.token);
    const auto& tables = core.tables;
    const auto local = tables.blob(tables.get(17, method.local_signature & rid_mask, 0));
    const auto locals = metadata::decode_local_signature_tree(core.image.bytes.data() + local.offset,
        local.size, local.offset, {tables.count(2), tables.count(1), scope.type_arity, scope.method_arity});
    require(locals.size() == 1 && locals.front().kind == result_type && !locals.front().variable &&
            (!value_result || locals.front().type_token == declaring),
            "unexpected conversion local storage");
    entry.signature = closed.signature;
    entry.storage = {tag, args.method.front()};
    entry.method_arguments = entry.signature.parameters;
    if (use_default) entry.declaring_arguments.push_back(entry.signature.result);

    // Resolve references in this body, never by looking up a token in the
    // caller. Other closures' conversion helpers remain unreachable here.
    uint32_t type = 0;
    for (const auto& ins : entry.code) {
        if (ins.op == 0xd0 || ins.op == 0x8c || ins.op == 0xa5) {
            if (ins.operand == scalar_) continue;
            require((ins.operand >> 24) == 27, "expected conversion TypeSpec");
            const auto spec = metadata::read_type_spec(core.pe, core.tables, ins.operand, scope);
            const auto kind = spec.type.kind;
            require((kind == E::MethodVar || (use_default && kind == E::Var)) && !spec.type.variable,
                    "wrong conversion generic operand");
            auto& token = kind == E::MethodVar ? variable_ : scalar_;
            require(!token || token == ins.operand, "ambiguous conversion generic operand");
            token = ins.operand;
        }
        if (ins.op != 0x28 || (ins.operand >> 24) != 6) continue;
        const auto& child = definition(core, ins.operand);
        if (child.type != "System.Type") continue;
        const bool handle = child.name == "GetTypeFromHandle";
        require(handle || child.name == "op_Equality", "unsupported Type operation");
        auto& fn = bodies_[handle ? FromHandle : Equality];
        if (fn.method) {
            require(fn.method == &child, "ambiguous conversion helper");
            continue;
        }
        const auto owner = bind_body(core, fn, child, handle ? 0x96 : 0x896, handle ? 1 : 2);
        require((!type || owner == type) && system_type(core, owner, "Type") &&
                core.classes.at(owner).attributes == 0x100081 && fn.locals.empty(),
                "unexpected conversion helper owner");
        type = owner;
        const auto tree = reader.read(child.token);
        const auto& nodes = tree.signature.children;
        const auto is_type = [&](const metadata::TypeNode& n) {
            return n.kind == E::Class && n.type_token == type;
        };
        require(!tree.generic_arity, "generic conversion helper");
        if (handle) {
            require(nodes.size() == 2 && is_type(nodes[0]) && nodes[1].kind == E::ValueType,
                    "invalid handle projection signature");
            field_ = handle_field(core, reader, nodes[1].type_token, type);
        } else {
            require(nodes.size() == 3 && nodes[0].kind == E::Boolean && is_type(nodes[1]) && is_type(nodes[2]),
                    "invalid Type comparison signature");
        }
    }
    require(scalar_ && variable_ && field_ && bodies_[Equality].method, "incomplete conversion closure");
    if (helpers) {
        const auto runtime = reader.read_field(field_).type.type_token;
        for (const auto& ins : bodies_[Equality].code) {
            require(ins.op != 0x75 || ins.operand == runtime, "wrong conversion runtime type");
        }
    }
    probe(helpers, entry.storage[1]);
}

void LinkedConversion::probe(const Helpers* helpers, uint8_t argument) const {
    uint32_t path = 0;
    do {
        Execution execution{*this, nullptr, helpers};
        execution.path = path;
        try {
            execution.start(argument);
        } catch (const Execution::ProbeThrow&) {
            // This validated branch terminates at a managed throw. Probe
            // any pending sibling before publishing the plan.
        }
        path = execution.next_path;
    } while (path);
}

interp::Result LinkedConversion::execute(int32_t value, const interp::Options& options) const {
    uint64_t output = 0;
    auto result = execute_bits(E::I4, static_cast<uint32_t>(value), output, options);
    if (!result.status) {
        const auto bits = static_cast<uint32_t>(output);
        std::memcpy(&result.value, &bits, sizeof(bits));
    }
    return result;
}

interp::Result LinkedConversion::execute_bits(E element, uint64_t value, uint64_t& output,
                                               const interp::Options& options) const {
    return invoke(element, value, output, options, nullptr);
}

interp::Result LinkedConversion::invoke(E element, uint64_t value, uint64_t& output,
                                       const interp::Options& options, const Helpers* helpers,
                                       const RunOperator* run_operator, uint64_t* upper,
                                       uint64_t second, uint64_t third) const {
    const auto* direct = helpers ? helpers->direct : nullptr;
    const auto& entry = direct ? direct->linked.function : bodies_[Entry];
    const auto tag = static_cast<uint8_t>(element);
    const auto valid_extra = [](uint8_t type, uint64_t bits) {
        if (type == value_tag) return bits <= UINT16_MAX;
        if (type == static_cast<uint8_t>(E::I4)) return bits <= UINT32_MAX;
        return !type && !bits;
    };
    if (bool(upper) != bool(helpers && helpers->wide.owner) ||
        (direct ? direct->input != tag : entry.storage.size() != 2 || entry.storage[1] != tag) ||
        !valid_extra(direct ? direct->second : 0, second) ||
        !valid_extra(direct ? direct->third : 0, third) ||
        (tag == value_tag && (!helpers || !helpers->operators.half || value > UINT16_MAX))) {
        return {2, 0, entry.method, 0, "conversion argument type mismatch", 0, nullptr, false, entry.origin};
    }
    Execution execution{*this, &options, helpers};
    execution.run_operator = run_operator;
    interp::Result result;
    try {
        const auto slot = execution.start(tag, value, second, third);
        output = slot.value;
        if (upper) *upper = slot.upper;
    } catch (const ir::Error& error) {
        result.status = error.status;
        result.reason = error.reason;
        result.method = &error.image->methods.at((error.token & rid_mask) - 1);
        result.image = error.image;
        result.il_offset = error.il_offset;
    }
    result.steps = execution.steps;
    return result;
}

LinkedScalarConversion::LinkedScalarConversion(const Module& core, E source, E destination)
    : LinkedScalarConversion(core, source, destination, IntegerConversionMode::Checked) {}

LinkedScalarConversion::LinkedScalarConversion(const Module& core, E source, E destination,
                                                 IntegerConversionMode mode)
    : helpers_(std::make_shared<LinkedConversion::Helpers>(core, scalar_node(source), destination, mode)),
      entry_(core, helpers_->entry, helpers_.get()) {}

interp::Result LinkedScalarConversion::execute_bits(E source, uint64_t value, uint64_t& output,
                                                      const interp::Options& options) const {
    return entry_.invoke(source, value, output, options, helpers_.get());
}

LinkedScalarConversion::LinkedScalarConversion(const Module& core, E source, const metadata::TypeNode& destination,
                                               IntegerConversionMode mode, const BindOperator& bind)
    : helpers_(std::make_shared<LinkedConversion::Helpers>(core, scalar_node(source), destination, mode, bind)),
      entry_(core, helpers_->entry, helpers_.get()) {}

interp::Result LinkedScalarConversion::execute_wide(E source, uint64_t value, uint64_t& lower, uint64_t& upper,
                                                     const interp::Options& options) const {
    return entry_.invoke(source, value, lower, options, helpers_.get(), nullptr, &upper);
}

LinkedScalarConversion::LinkedScalarConversion(const Module& core, const LinkedTarget& op,
                                               const LinkedSignature& slots, const BindOperator& bind)
    : helpers_(std::make_shared<LinkedConversion::Helpers>(core, op, slots, bind)),
      entry_(core, op, helpers_.get()) {}

interp::Result LinkedScalarConversion::execute_named(E source, uint64_t value, uint64_t& output,
                                                    const interp::Options& options, const RunOperator& run,
                                                    uint64_t second, uint64_t third) const {
    return entry_.invoke(source, value, output, options, helpers_.get(), &run, nullptr, second, third);
}

const Method& LinkedScalarConversion::method() const noexcept {
    if (helpers_ && helpers_->direct) return *helpers_->direct->linked.function.method;
    if (helpers_ && helpers_->integer_wrapper) return *helpers_->integer_wrapper->method;
    return *entry_.bodies_.front().method;
}

size_t LinkedScalarConversion::bytes() const noexcept {
    if (!helpers_) return entry_.bytes();
    size_t total = helpers_->direct ? 0 : entry_.bytes();
    if (helpers_->integer_wrapper) total += helpers_->integer_wrapper->method->il_size;
    for (const auto& op : helpers_->decimal_operators) total += op.second->bytes();
    for (const auto& op : helpers_->operators.scalar_calls) total += op.second->bytes();
    for (const auto& pair : helpers_->wide.methods) total += pair.second.linked.function.method->il_size;
    for (const auto& pair : helpers_->operators.methods) total += pair.second.linked.function.method->il_size;
    if (helpers_->direct) return total;
    return total + helpers_->from.body.function.method->il_size + helpers_->to.body.function.method->il_size +
           (helpers_->getter.method ? helpers_->getter.method->il_size : 0) +
           (helpers_->forward.method ? helpers_->forward.method->il_size : 0);
}

LinkedScalarConversion::LinkedScalarConversion(const Module& core, const metadata::TypeNode& source,
                                               E destination, IntegerConversionMode mode, const Method* wrapper,
                                               const BindOperator& bind)
    : helpers_([&] {
          require(source.kind == E::ValueType, "expected named Half argument");
          auto helpers = std::make_shared<LinkedConversion::Helpers>(core, source, destination, mode);
          if (wrapper) helpers->bind_integer_wrapper(core, *wrapper, bind);
          return helpers;
      }()),
      entry_(core, helpers_->entry, helpers_.get()) {}

LinkedHalfConversion::LinkedHalfConversion(const Module& core, const metadata::TypeNode& source, E destination,
                                            IntegerConversionMode mode)
    : plan_(core, source, destination, mode) {}

LinkedHalfConversion::LinkedHalfConversion(const Module& core, E destination, const Method& wrapper,
                                            const BindOperator& bind)
    : plan_(core, [&] {
          require(&definition(core, wrapper.token) == &wrapper, "foreign Half integer conversion");
          metadata::TypeNode source;
          source.kind = E::ValueType;
          source.type_token = core.owners.at(wrapper.token);
          return source;
      }(), destination, IntegerConversionMode::Saturating, &wrapper, bind) {}

interp::Result LinkedHalfConversion::execute_bits(uint16_t storage, uint64_t& output,
                                                  const interp::Options& options) const {
    return plan_.execute_bits(E::ValueType, storage, output, options);
}

LinkedSignature LinkedHalfConversion::slots() const {
    const auto& fn = plan_.entry_.bodies_.front();
    require(fn.signature.parameters.size() == 1 &&
            fn.signature.parameters.front() == Type{Kind::HalfBits, plan_.helpers_->operators.half},
            "unverified named conversion argument");
    // The caller's Kind::HalfBits is the resolved framework value. A
    // CoreLib-local token must not escape into its TypeRef namespace.
    return {{fn.signature.result, {{Kind::HalfBits}}, false}, plan_.helpers_->output, {value_tag}};
}

LinkedIntegerConversion::LinkedIntegerConversion(const Module& core, E source, E destination,
                                                 IntegerConversionMode mode)
    : plan_([&] {
          require(integer_tag(static_cast<uint8_t>(source)) && integer_tag(static_cast<uint8_t>(destination)) &&
                  (mode != IntegerConversionMode::Checked || source != destination),
                  "unsupported integer conversion pair");
          return LinkedScalarConversion(core, source, destination, mode);
      }()) {}

// The registry supplies either a resolved direct MethodSpec or the original
// constrained callsite and its validated closed implementation. Keep the
// caller scopes and prefix token, independently of the physical signature.
LinkedGraph::LinkedGraph(const ManagedCalls* owner, const Image& source, uint32_t member, const Module& core,
                         const LinkedTarget& target, const LinkedSignature& slots, const Function& caller,
                         uint32_t constraint, std::shared_ptr<const LinkedScalarConversion> conversion)
    : owner_(owner), source_(&source), member_(member), constructed_(true),
      method_arguments_(caller.method_arguments), declaring_arguments_(caller.declaring_arguments),
      conversion_(std::move(conversion)), constraint_(constraint),
      caller_token_(caller.method ? caller.method->token : 0) {
    if (conversion_ && conversion_->helpers_ && conversion_->helpers_->direct) {
        require(member >> 24 == 10 && !constraint && caller_token_ && target.image == &core.image &&
                target.method == &conversion_->method() && target.arguments.empty() && !target.inherited,
                "invalid Half operator scope");
        // The MemberRef and all named types were resolved in their original
        // images. No method instantiation or caller-local TypeDef is attached.
        constructed_ = false;
        method_arguments_.clear();
        declaring_arguments_.clear();
        bytes_ = conversion_->bytes();
        for (const auto& op : conversion_->helpers_->operators.scalar_calls)
            frame_bytes_ += op.second->frame_bytes();
        auto& root = functions_.emplace_back();
        root.module = &core;
        root.slots = slots;
        root.function.method = target.method;
        root.function.owner = core.owners.at(target.method->token);
        root.function.origin = &core.image;
        root.function.signature = slots.signature;
        root.function.storage.push_back(slots.result);
        root.function.storage.insert(root.function.storage.end(), slots.parameters.begin(), slots.parameters.end());
        return;
    }
    const bool value_result = conversion_ && conversion_->helpers_ && conversion_->helpers_->named_result();
    const bool half = conversion_ && conversion_->helpers_ &&
                      conversion_->helpers_->operators.half &&
                      slots.signature.parameters.size() == 1 &&
                      slots.signature.parameters.front() == Type{Kind::HalfBits};
    const bool integer_wrapper = half && conversion_->helpers_->integer_wrapper;
    require(member >> 24 == 43 && target.image == &core.image && target.method &&
            !target.inherited && target.arguments.enum_types.empty() &&
            (target.arguments.declaring.empty() || (constraint && target.arguments.declaring.size() == 1 &&
                                                     target.arguments.declaring.front() == slots.result)) &&
            slots.parameters.size() == 1 && target.arguments.method.size() == 1 &&
            target.arguments.method.front() == (integer_wrapper ? slots.result : slots.parameters.front()) &&
            (half ? slots.parameters.front() == value_tag : scalar_tag(slots.parameters.front())) &&
            (scalar_tag(slots.result) || (value_result && slots.result == value_tag)),
            "invalid direct conversion scope");
    const auto input = static_cast<E>(slots.parameters.front());
    const auto result = static_cast<E>(slots.result);
    const auto& name = target.method->name;
    if (value_result) {
        require((!constraint || (constraint >> 24 == 27 && scoped() && target.arguments.declaring.empty())) &&
                caller_token_ && slots.result == value_tag && slots.signature.parameters.size() == 1 &&
                slots.signature.parameters.front() == Type{width(slots.parameters.front())} &&
                slots.signature.result == Type{conversion_->helpers_->result_kind()} &&
                conversion_->helpers_->destination_type == core.owners.at(target.method->token) &&
                conversion_->helpers_->input == slots.parameters.front(), "invalid value conversion");
        if (conversion_->helpers_->half_result()) {
            require(conversion_->helpers_->operators.half == core.owners.at(target.method->token),
                    "invalid direct Half result");
            for (const auto& op : conversion_->helpers_->operators.scalar_calls)
                frame_bytes_ += op.second->frame_bytes();
        }
        for (const auto& op : conversion_->helpers_->decimal_operators) frame_bytes_ += op.second->frame_bytes();
    } else if (constraint) {
        require(conversion_ && constraint >> 24 == 27 && caller_token_ && scoped(),
                "invalid constrained conversion scope");
    } else if (half) {
        if (integer_wrapper) {
            for (const auto& op : conversion_->helpers_->operators.scalar_calls)
                frame_bytes_ += op.second->frame_bytes();
        }
        require(caller_token_ && target.arguments.declaring.empty() && &conversion_->method() == target.method,
                "invalid direct Half conversion scope");
    } else if (name == "CreateChecked" && input == result && integer_tag(slots.result)) {
        conversion_.reset(new LinkedScalarConversion(core, target));
    } else {
        require(name == "CreateChecked" || name == "CreateSaturating" || name == "CreateTruncating",
                "unsupported direct scalar conversion");
        const auto mode = name == "CreateChecked" ? IntegerConversionMode::Checked :
                          name == "CreateSaturating" ? IntegerConversionMode::Saturating :
                                                       IntegerConversionMode::Truncating;
        conversion_ = std::make_shared<LinkedScalarConversion>(core, input, result, mode);
    }
    require(&conversion_->method() == target.method, "wrong scalar conversion implementation");
    bytes_ = conversion_->bytes();
    // All inner operands are scalars or local borrows. Only the caller's
    // frame needs GC roots. Keep exact argument tags on the sealed edge.
    auto& root = functions_.emplace_back();
    root.module = &core;
    root.arguments = target.arguments;
    root.slots = slots;
    root.function.method = target.method;
    root.function.owner = core.owners.at(target.method->token);
    root.function.origin = &core.image;
    root.function.signature = slots.signature;
    if (integer_wrapper) root.function.method_arguments.push_back(slots.signature.result);
    else root.function.method_arguments = slots.signature.parameters;
    if (!target.arguments.declaring.empty()) root.function.declaring_arguments.push_back(slots.signature.result);
    root.function.storage = {slots.result, slots.parameters.front()};
}

}  // namespace novaclr::vm::typed
