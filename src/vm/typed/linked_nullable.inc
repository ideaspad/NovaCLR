#include "vm/typed/linked_nullable.h"
#include "vm/typed/linked_time_comparer.h"

#include "metadata/user_string.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/generic.h"
#include "vm/typed/generic_virtual.h"
#include "vm/typed/nullable_enum.h"
#include "vm/typed/remote_static.h"

namespace novaclr::vm::typed {
namespace nullable_detail {

constexpr uint32_t mask = 0xffffffu;

inline void require(bool condition) {
    if (!condition) throw metadata::ParseError{5, 0, "unsupported linked nullable body"};
}

inline Type payload(Type owner, uint32_t enum_tag) {
    // For a local enum, id is the checked value__ storage tag. The
    // registered generic closure must still name this precise TypeDef.
    if (enum_tag) {
        require(local_nullable_enum(owner) && owner.kind == Kind::NullableNumeric &&
                enum_tag >= 4 && enum_tag <= 11);
        return {enum_tag >= 10 ? Kind::I64 : Kind::I32, owner.token};
    }
    if (owner == Type{Kind::NullableInt}) return {Kind::I32};
    if (owner == Type{Kind::NullableNumeric, 10}) return {Kind::I64};
    require(owner.kind == Kind::NullableStruct);
    return {Kind::Struct, owner.token};
}

inline Call binding(Type owner, uint32_t token, std::string_view name, const Shape& signature, bool object,
                    uint32_t enum_tag = 0) {
    auto value = payload(owner, enum_tag);
    if (enum_tag) value.token = 0;
    const auto member = [&](Type result, std::initializer_list<Type> args) {
        return Call{{result, args, true}, owner, token, Builtin::LinkedNullable, enum_tag};
    };
    if (object) {
        if (name == "GetHashCode" && signature.end({0x20, 0, 8})) return member({Kind::I32}, {});
        if (name == "ToString" && signature.end({0x20, 0, 14})) return member({Kind::String}, {});
        if (name == "Equals" && signature.end({0x20, 1, 2, 0x1c}))
            return member({Kind::I32}, {{Kind::Object}});
        return {};
    }
    if (name == ".ctor" && signature.end({0x20, 1, 1, 0x13, 0})) return member({}, {value});
    if (name == "get_HasValue" && signature.end({0x20, 0, 2})) return member({Kind::I32}, {});
    if ((name == "get_Value" || name == "GetValueOrDefault") && signature.end({0x20, 0, 0x13, 0}))
        return member(value, {});
    if (name == "GetValueOrDefault" && signature.end({0x20, 1, 0x13, 0, 0x13, 0}))
        return member(value, {value});
    return {};
}

inline const Method& method(const Module& core, uint32_t token) {
    const auto row = token & mask;
    require((token >> 24) == 6 && row && row <= core.image.methods.size());
    const auto& body = core.image.methods[row - 1];
    require(body.token == token && body.rva && !body.impl_flags);
    return body;
}

// Restrict dispatch to ordinary reuse-slot overrides. A same-name overload
// or an explicit MethodImpl must not redirect the resolved Object slot.
inline uint32_t override_slot(const Module& module, uint32_t owner, const metadata::MemberIdentity& ref,
                              bool allow_inherited = false) {
    const auto& t = module.tables;
    const auto rid = owner & mask;
    require(owner >> 24 == 2 && rid && rid <= t.count(2));
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    uint32_t selected = 0;
    for (auto i = t.get(2, rid, 5); i < end; ++i) {
        if (t.string(t.get(6, i, 3)) != ref.name) continue;
        const auto blob = t.blob(t.get(6, i, 4));
        if (blob.size != ref.signature.size() ||
            !std::equal(ref.signature.begin(), ref.signature.end(), module.image.bytes.data() + blob.offset))
            continue;
        const auto& m = method(module, 0x06000000u | i);
        require(!selected && m.il_size && m.flags == 0xc6 && m.name == ref.name &&
                module.owners.at(m.token) == owner);
        selected = m.token;
    }
    require(selected || allow_inherited);
    for (uint32_t i = 1; i <= t.count(25); ++i) {
        if (t.get(25, i, 0) != rid) continue;
        const auto decl = t.get(25, i, 2);
        const auto table = (decl & 1u) ? 10u : 6u;
        const auto row = decl >> 1;
        require(row && row <= t.count(table) &&
                t.string(t.get(table, row, table == 10 ? 1 : 3)) != ref.name);
    }
    return selected;
}

// The constrained call has no Nullable MemberRef. Validate the closed
// type's one struct constraint explicitly in the registered implementation.
inline void check_parameter(const Module& core, uint32_t owner, uint32_t base) {
    const auto& t = core.tables;
    uint32_t parameter = 0;
    for (uint32_t i = 1; i <= t.count(42); ++i) {
        if (t.get(42, i, 2) != ((owner & mask) << 1)) continue;
        require(!parameter && !t.get(42, i, 0) && t.get(42, i, 1) == 0x18);
        parameter = i;
    }
    require(parameter != 0);
    bool found = false;
    for (uint32_t i = 1; i <= t.count(44); ++i) {
        if (t.get(44, i, 0) != parameter) continue;
        require(!found && t.get(44, i, 1) == ((base & mask) << 2));
        found = true;
    }
    require(found);
}

// Only primitive, sequential fields with complete byte coverage may use
// the bitwise ValueType path. Neither stack widths nor TypeDef size alone
// establish that a box is free of padding, floating values and references.
inline std::vector<ValueMember> comparison_layout(const Module& source, uint32_t token) {
    const auto check = [](bool ok) {
        if (!ok) throw metadata::ParseError{5, 0, "unsupported nullable bitwise layout"};
    };
    const auto& t = source.tables;
    const auto owner = token & mask;
    check(token >> 24 == 2 && owner && owner <= t.count(2) && (t.get(2, owner, 0) & 0x18u) == 8);
    for (uint32_t i = 1; i <= t.count(15); ++i) check(t.get(15, i, 2) != owner);
    const auto first = t.get(2, owner, 4);
    const auto last = owner == t.count(2) ? t.count(4) + 1 : t.get(2, owner + 1, 4);
    for (uint32_t i = 1; i <= t.count(16); ++i) {
        const auto field = t.get(16, i, 1);
        check(field < first || field >= last);
    }
    const auto layout = ValueLayout::load(source.image, token);
    std::vector<ValueMember> fields;
    uint32_t offset = 0;
    for (auto i = first; i < last; ++i) {
        if (t.get(4, i, 0) & 0x10) continue;
        const auto sig = t.blob(t.get(4, i, 2));
        check(sig.size == 2 && source.image.bytes.at(sig.offset) == 6);
        const auto tag = source.image.bytes.at(sig.offset + 1);
        check(tag >= 4 && tag <= 11);
        const auto* field = layout.member(0x04000000u | i);
        check(field && field->offset == offset && field->size == (1u << ((tag - 4u) / 2)) &&
              !field->nested_type && field->reference == ReferenceField::None);
        fields.push_back(*field);
        offset += field->size;
    }
    check(offset && offset == layout.descriptor().size_bytes);
    return fields;
}

}  // namespace nullable_detail

bool LinkedNullable::declaration_matches(const Call& other) const {
    return other.method == binding_.method && other.builtin == Builtin::LinkedNullable &&
           other.owner == binding_.owner && other.id == binding_.id &&
           other.signature.instance == binding_.signature.instance &&
           other.signature.result == binding_.signature.result &&
           other.signature.parameters == binding_.signature.parameters;
}

bool LinkedNullable::closed_callback() const {
    return callback_ && closed_static_receiver({Kind::Struct, binding_.owner.token});
}

bool LinkedNullable::matches(const Call& other) const {
    return declaration_matches(other) &&
           (closed_callback() ? other.specialization >> 24 == 0xff : !other.specialization);
}

// The shared graph retains the physical MethodDef only. The executable key
// belongs to the plan, whose declaring arguments must match the value pool.
ClosedMethod LinkedNullable::close_callback(const Module& caller) const {
    using nullable_detail::require;
    require(closed_callback());
    const Type payload{Kind::Struct, binding_.owner.token};
    const auto node = generic_argument_node(caller, payload);
    const auto& method = nullable_detail::method(caller, callback_);
    require(node.kind == metadata::ElementType::GenericInst && node.children.size() == 2 &&
            node.children.front().kind == metadata::ElementType::ValueType &&
            node.children.front().type_token == caller.owners.at(callback_));
    metadata::validate_generic_method_constraints(caller.pe, caller.tables, callback_, {node.children.back()}, {});
    const auto argument = generic_argument_type(caller, node.children.back());
    require(constrained_value_type(caller, node.children.front().type_token, {argument}) == payload);
    auto closed = constrained_body(caller, method, {argument}, {});
    require(closed.signature.instance && closed.signature.result == binding_.signature.result &&
            closed.signature.parameters == binding_.signature.parameters);
    return closed;
}

Call LinkedNullable::candidate(const Module& source, uint32_t token, const Function& scope, uint32_t constraint) {
    const auto& t = source.tables;
    const auto row = token & nullable_detail::mask;
    if (scope.origin || !row) return {};
    if (!constraint && (token >> 24) == 43) {
        if (row > t.count(43)) return {};
        const auto base = t.get(43, row, 0);
        const auto member = base >> 1;
        if (!(base & 1u) || !member || member > t.count(10)) return {};
        const auto parent = t.get(10, member, 0);
        if ((parent & 7u) != 1 || !runtime_type(source, parent >> 3, "Nullable") ||
            t.string(t.get(10, member, 1)) != "Equals") return {};
        Shape sig(source, t.blob(t.get(10, member, 2)));
        if (!sig.take({0x10, 1, 2, 2})) return {};
        for (size_t i = 0; i < 2; ++i) {
            if (!sig.take({0x15, 0x11}) || !sig.runtime("Nullable`1") || !sig.take({1, 0x1e, 0}))
                return {};
        }
        if (!sig.end()) return {};
        Shape spec(source, t.blob(t.get(43, row, 1)));
        uint32_t token_def = 0;
        if (!spec.take({0x0a, 1, 0x11}) || !spec.type_def(token_def) || !spec.end()) return {};
        const auto tag = enum_storage_tag(source, token_def);
        if (!tag) return {};
        validate_enum_storage(source, token_def);
        const Type owner{Kind::NullableNumeric, token_def};
        return {{{Kind::I32}, {owner, owner}, false}, owner, token, Builtin::LinkedNullable, tag};
    }
    if ((token >> 24) != 10 || row > t.count(10)) return {};
    const auto parent = t.get(10, row, 0);
    if (constraint) {
        if ((constraint >> 24) != 27 || (parent & 7u) != 1 ||
            !runtime_type(source, parent >> 3, "Object")) return {};
    } else if ((parent & 7u) != 4) return {};
    const auto id = constraint ? constraint & nullable_detail::mask : parent >> 3;
    if (!id || id > t.count(27)) return {};
    Shape type(source, t.blob(t.get(27, id, 0)));
    if (!type.take({0x15, 0x11}) || !type.runtime("Nullable`1") || !type.take({1})) return {};
    // These two closed scalar types also have typed vector storage.
    // Constrained dispatch still requires a verified local value type.
    if (!constraint && (type.end({8}) || type.end({10}))) {
        const auto optional = type.end({8}) ? Type{Kind::NullableInt} : Type{Kind::NullableNumeric, 10};
        return nullable_detail::binding(optional, token, t.string(t.get(10, row, 1)),
                                        Shape(source, t.blob(t.get(10, row, 2))), false);
    }
    // A direct closed enum uses an integer stack slot. Only the payload
    // moves through that slot, never the Nullable<T> receiver identity.
    {
        auto argument = type;
        uint32_t token_def = 0;
        if (argument.take({0x11}) && argument.type_def(token_def) && argument.end()) {
            if (const auto tag = enum_storage_tag(source, token_def)) {
                validate_enum_storage(source, token_def);
                const auto name = t.string(t.get(10, row, 1));
                if (constraint && name != "Equals" && name != "GetHashCode") return {};
                return nullable_detail::binding({Kind::NullableNumeric, token_def}, token,
                    name, Shape(source, t.blob(t.get(10, row, 2))), constraint != 0, tag);
            }
        }
    }
    const auto spec = 0x1b000000u | id;
    uint32_t owner = 0;
    if (type.take({0x11}) || type.take({0x15, 0x11})) {
        if (!type.type_def(owner)) return {};
    } else if (type.take({0x13}) || type.take({0x1e})) {
        const auto declaration = metadata::read_type_spec(source.pe, t, spec,
            {static_cast<uint32_t>(scope.declaring_arguments.size()),
             static_cast<uint32_t>(scope.method_arguments.size())});
        const auto& variable = declaration.type.children.at(1);
        const auto& values = variable.kind == metadata::ElementType::Var
            ? scope.declaring_arguments : scope.method_arguments;
        if (variable.variable >= values.size() || values[variable.variable].kind != Kind::Struct) return {};
    } else return {};
    const auto optional = closed_type(source, spec, scope.method_arguments, scope.declaring_arguments);
    if (optional.kind != Kind::NullableStruct) return {};
    return nullable_detail::binding(optional, token, t.string(t.get(10, row, 1)),
                                    Shape(source, t.blob(t.get(10, row, 2))), constraint != 0);
}

struct LinkedNullable::Binder {
    LinkedNullable& graph;
    const Module& core;
    uint32_t owner;

    static void check(bool condition) { nullable_detail::require(condition); }

    void layout() const {
        const auto& t = core.tables;
        const auto row = owner & nullable_detail::mask;
        check((owner >> 24) == 2 && row && row <= t.count(2) && t.get(2, row, 0) == 0x102109u &&
              t.string(t.get(2, row, 1)) == "Nullable`1" && t.string(t.get(2, row, 2)) == "System");
        const auto base = t.get(2, row, 3);
        check(!(base & 3u) && (base >> 2) && (base >> 2) <= t.count(2) &&
              t.string(t.get(2, base >> 2, 1)) == "ValueType" && t.string(t.get(2, base >> 2, 2)) == "System");
        const auto first = t.get(2, row, 4);
        const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
        check(first && end == first + 2 && end <= t.count(4) + 1 &&
              t.get(4, first, 0) == 0x21 && t.string(t.get(4, first, 1)) == "hasValue" &&
              Shape(core, t.blob(t.get(4, first, 2))).end({6, 2}) &&
              t.get(4, first + 1, 0) == 3 && t.string(t.get(4, first + 1, 1)) == "value" &&
              Shape(core, t.blob(t.get(4, first + 1, 2))).end({6, 0x13, 0}));
    }

    Edge field(uint32_t token) const {
        const auto& t = core.tables;
        const auto row = token & nullable_detail::mask;
        check((token >> 24) == 10 && row && row <= t.count(10));
        const auto parent = t.get(10, row, 0);
        check((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27));
        Shape shape(core, t.blob(t.get(27, parent >> 3, 0)));
        uint32_t type = 0;
        check(shape.take({0x15, 0x11}) && shape.type_def(type) && type == owner && shape.end({1, 0x13, 0}));
        const auto name = t.string(t.get(10, row, 1));
        const Shape sig(core, t.blob(t.get(10, row, 2)));
        if (name == "hasValue" && sig.end({6, 2})) return Edge::Present;
        check(name == "value" && sig.end({6, 0x13, 0}));
        return Edge::Payload;
    }

    enum class Slot { Receiver, Integer, Payload, Address, Object, Null, Text, Exception };
    struct State {
        std::vector<Slot> stack;
        bool present = false;
        bool payload = false;
        bool reached = false;

        void take(Slot kind) {
            check(!stack.empty() && stack.back() == kind);
            stack.pop_back();
        }

        void merge(const State& incoming) {
            if (!reached) *this = incoming;
            else check(stack == incoming.stack && present == incoming.present && payload == incoming.payload);
        }
    };

    Edge call(size_t depth, const Instruction& ins, State& state) {
        const auto& m = nullable_detail::method(core, ins.operand);
        const Shape sig(core, {m.signature_offset, m.signature_size});
        if (depth == 0) {
            check(ins.op == 0x28 && graph.body(0).fn.method->name == "get_Value" &&
                  m.type == "System.ThrowHelper" && m.flags == 0x93 && sig.end({0, 0, 1}) &&
                  m.name == "ThrowInvalidOperationException_InvalidOperation_NoValue");
        } else if (depth == 1 && ins.op == 0x28) {
            check(m.type == "System.SR" && m.name == "get_InvalidOperation_NoValue" &&
                  m.flags == 0x893 && sig.end({0, 0, 14}));
            state.stack.push_back(Slot::Text);
        } else if (depth == 1) {
            check(ins.op == 0x73 && m.type == "System.InvalidOperationException" &&
                  m.name == ".ctor" && m.flags == 0x1886 && sig.end({0x20, 1, 1, 14}));
            state.take(Slot::Text);
            state.stack.push_back(Slot::Exception);
            return Edge::Allocate;
        } else {
            check(ins.op == 0x28 && m.type == "System.SR" && m.name == "GetResourceString" &&
                  m.flags == 0x93 && sig.end({0, 1, 14, 14}));
            state.take(Slot::Text);
            state.stack.push_back(Slot::Text);
            return Edge::Resource;
        }
        bind(m, depth + 1);
        return Edge::Child;
    }

    void bind(const Method& method, size_t depth) {
        auto& body = graph.bodies_.at(depth);
        auto& fn = body.fn;
        if (fn.method) {
            check(fn.method == &method);
            return;
        }
        check(method.il_size && method.il_size <= 256 && method.max_stack && method.max_stack <= 8 &&
              !method.has_sections && !method.local_signature && !method.local_count);
        fn.method = &method;
        fn.origin = &core.image;
        fn.owner = core.owners.at(method.token);
        decode(core, fn);
        check(!fn.code.empty());
        body.edges.resize(fn.code.size());
        graph.bytes_ += fn.code.size() * (sizeof(Instruction) + sizeof(Edge));

        const auto& sig = graph.call().signature;
        std::vector<State> flow(fn.code.size());
        flow.front().reached = true;
        const bool ctor = depth == 0 && graph.constructor();
        const bool dispatch = depth == 0 && graph.dispatch();
        bool literal = false;
        bool callback = false;
        for (size_t pc = 0; pc < fn.code.size(); ++pc) {
            const auto& ins = fn.code[pc];
            auto& edge = body.edges[pc];
            auto state = flow[pc];
            check(state.reached && (!ins.constraint || ins.op == 0x6f) && !ins.read_only && !ins.is_volatile &&
                  !ins.tail && !ins.alignment);
            switch (ins.op) {
            case 0: break;
            case 0x02: case 0x03: case 0x0e: case 0xfe09:
                check(!depth && ins.operand <= sig.parameters.size());
                state.stack.push_back(!ins.operand ? Slot::Receiver : dispatch ? Slot::Object : Slot::Payload);
                break;
            case 0x14:
                check(dispatch);
                state.stack.push_back(Slot::Null);
                break;
            case 0xfe01:
                check(dispatch);
                state.take(Slot::Null);
                state.take(Slot::Object);
                state.stack.push_back(Slot::Integer);
                break;
            case 0x16: case 0x17:
                check(ctor || dispatch);
                state.stack.push_back(Slot::Integer);
                break;
            case 0x7c:
                check(dispatch && field(ins.operand) == Edge::Payload);
                state.take(Slot::Receiver);
                state.stack.push_back(Slot::Address);
                edge = Edge::Payload;
                break;
            case 0x7b: case 0x7d: {
                check(!depth);
                edge = field(ins.operand);
                const auto kind = edge == Edge::Payload ? Slot::Payload : Slot::Integer;
                if (ins.op == 0x7b) {
                    check(!ctor);
                    state.take(Slot::Receiver);
                    state.stack.push_back(kind);
                } else {
                    auto& written = edge == Edge::Payload ? state.payload : state.present;
                    check(ctor && !written);
                    state.take(kind);
                    state.take(Slot::Receiver);
                    written = true;
                }
                break;
            }
            case 0x2c: case 0x2d: case 0x39: case 0x3a:
                if (dispatch && !state.stack.empty() && state.stack.back() == Slot::Object)
                    state.take(Slot::Object);
                else state.take(Slot::Integer);
                check(ins.target > pc && ins.target < flow.size());
                flow[ins.target].merge(state);
                break;
            case 0x72:
                check(!literal && ((dispatch && sig.result == Type{Kind::String}) || depth == 2));
                literal = true;
                graph.key_ = metadata::UserStringHeap(core.pe).read(ins.operand, method.il_offset + ins.il + 1, 256);
                check(dispatch || !graph.key_.empty());
                graph.bytes_ += graph.key_.size() * sizeof(char16_t);
                state.stack.push_back(Slot::Text);
                break;
            case 0x6f: {
                const auto row = ins.constraint & nullable_detail::mask;
                check(dispatch && !callback && ins.operand == graph.declaration_ &&
                      ins.constraint >> 24 == 27 && row && row <= core.tables.count(27) &&
                      Shape(core, core.tables.blob(core.tables.get(27, row, 0))).end({0x13, 0}));
                if (!sig.parameters.empty()) state.take(Slot::Object);
                state.take(Slot::Address);
                state.stack.push_back(sig.result == Type{Kind::String} ? Slot::Text : Slot::Integer);
                edge = Edge::Override;
                callback = true;
                break;
            }
            case 0x28: case 0x73:
                edge = call(depth, ins, state);
                break;
            case 0x7a:
                check(depth == 1);
                state.take(Slot::Exception);
                check(state.stack.empty());
                continue;
            case 0x2a:
                if (depth == 2) state.take(Slot::Text);
                else if (ctor) check(state.present && state.payload);
                else {
                    check(!depth);
                    // T may itself be Int32. Keep it distinct from the presence bit.
                    state.take(!dispatch && method.name != "get_HasValue" ? Slot::Payload :
                               sig.result.kind == Kind::String ? Slot::Text : Slot::Integer);
                }
                check(state.stack.empty());
                continue;
            default:
                check(false);
            }
            check(pc + 1 < flow.size() && state.stack.size() <= 2 && state.stack.size() <= method.max_stack);
            flow[pc + 1].merge(state);
        }
        check(callback == dispatch);
    }

#include "vm/typed/linked_nullable_equality.inc"
};

LinkedNullable::LinkedNullable(const Module& core, uint32_t owner, uint32_t target, const Call& call,
                               uint32_t comparer, std::shared_ptr<const LinkedTimeDefault> getter,
                               std::shared_ptr<const LinkedTimeDefault> operation)
    : core_(core), binding_(call), declaration_(0), callback_(0),
      equality_default_(std::move(getter)), equality_operation_(std::move(operation)) {
    nullable_detail::require(equality_default_ && equality_operation_ &&
        !equality_default_->scalar_operation() && equality_operation_->scalar_operation() &&
        equality_default_->type() == equality_operation_->type() &&
        local_comparer_owner(equality_default_->type()) == call.owner.token &&
        !call.signature.instance && call.signature.result == Type{Kind::I32} &&
        call.signature.parameters == std::vector<Type>{call.owner, call.owner} &&
        call.owner.kind == Kind::NullableNumeric && call.id >= 4 && call.id <= 11);
    Binder binder{*this, core, owner};
    binder.equality(nullable_detail::method(core, target), comparer);
    bytes_ += equality_default_->bytes() + equality_operation_->bytes();
}

LinkedNullable::LinkedNullable(const Module& core, uint32_t owner, uint32_t target, const Call& call,
                               uint32_t declaration, uint32_t callback, const Module* payload,
                               std::shared_ptr<const LinkedTimeDefault> enum_operation)
    : core_(core), binding_(call), declaration_(declaration), callback_(callback) {
    const auto& method = nullable_detail::method(core, target);
    nullable_detail::require(dispatch() || (!callback && !enum_operation));
    const auto flags = dispatch() ? 0xc6u : constructor() ? 0x1886u :
                       method.name == "GetValueOrDefault" ? 0x86u : 0x886u;
    nullable_detail::require(!call.specialization && core.owners.at(target) == owner && method.flags == flags &&
        declaration_matches(nullable_detail::binding(call.owner, call.method, method.name,
            Shape(core, {method.signature_offset, method.signature_size}), dispatch(), call.id)));
    Binder binder{*this, core, owner};
    binder.layout();
    binder.bind(method, 0);
    if (dispatch() && !callback) {
        if (enum_operation) {
            nullable_detail::require(local_nullable_enum(call.owner) &&
                call.owner.kind == Kind::NullableNumeric && call.id >= 4 && call.id <= 11 &&
                (method.name == "Equals" || method.name == "GetHashCode") &&
                enum_operation->scalar_operation() &&
                local_comparer_owner(enum_operation->type()) == call.owner.token &&
                enum_operation->enum_slot().type == "System.Enum" &&
                enum_operation->enum_slot().name == method.name);
            equality_operation_ = std::move(enum_operation);
            bytes_ += equality_operation_->bytes();
        } else {
            auto operation = LinkedTypeQuery::Entry::ValueDisplay;
            if (method.name == "Equals" || method.name == "GetHashCode") {
                nullable_detail::require(payload != nullptr);
                fields_ = nullable_detail::comparison_layout(*payload, call.owner.token);
                bytes_ += fields_.size() * sizeof(ValueMember);
                operation = method.name == "Equals" ? LinkedTypeQuery::Entry::ValueEquals :
                                                      LinkedTypeQuery::Entry::ValueHash;
            } else nullable_detail::require(method.name == "ToString");
            inherited_ = std::make_unique<LinkedTypeQuery>(core, declaration, operation);
            bytes_ += inherited_->bytes();
        }
    }
}

}  // namespace novaclr::vm::typed
