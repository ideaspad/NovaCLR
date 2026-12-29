#include "vm/typed/linked_list_add.h"
#include "vm/typed/list_array_views.h"
#include "vm/typed/list_value.h"

#include "metadata/generic_constraints.h"
#include "vm/numeric/float_ops.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <new>
#include <string_view>

namespace novaclr::vm::typed {
namespace {
using E = metadata::ElementType;
using metadata::TypeNode;
constexpr uint32_t mask = 0x00ffffffu;
constexpr uint32_t max_stack = 8;
constexpr uint32_t max_body = 512;
constexpr std::string_view list_type = "System.Collections.Generic.List`1";

void require(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

bool variable(const TypeNode& node) {
    return node.kind == E::Var && !node.variable;
}

bool array(const TypeNode& node) {
    return node.kind == E::SzArray && node.children.size() == 1 && variable(node.children[0]);
}

bool system_type(const Module& core, uint32_t token, std::string_view name) {
    const auto found = core.classes.find(token);
    return found != core.classes.end() && !found->second.enclosing && !found->second.generic &&
           core.tables.string(core.tables.get(2, token & mask, 1)) == name &&
           core.tables.string(core.tables.get(2, token & mask, 2)) == "System";
}

const Method& definition(const Module& core, uint32_t token) {
    const auto row = token & mask;
    require(token >> 24 == 6 && row && row <= core.image.methods.size(), "expected list MethodDef");
    const auto& method = core.image.methods[row - 1];
    const auto& t = core.tables;
    const auto blob = t.blob(t.get(6, row, 4));
    require(method.token == token && t.get(6, row, 0) == method.rva &&
            t.get(6, row, 1) == method.impl_flags && t.get(6, row, 2) == method.flags &&
            t.string(t.get(6, row, 3)) == method.name && blob.offset == method.signature_offset &&
            blob.size == method.signature_size, "list MethodDef metadata mismatch");
    return method;
}
}  // namespace

struct LinkedListAdd::Binder {
    const Module& core;
    const metadata::Tables& t;
    metadata::MethodSignatureReader reader;
    uint32_t owner;
    uint32_t row;
    uint8_t element;
    std::array<const Method*, Count> methods{};
    std::array<uint32_t, 4> fields{};

    Binder(const Module& module, const Method& root, Body root_id, uint8_t tag)
        : core(module), t(core.tables), reader(core.pe, t), owner(core.owners.at(root.token)),
          row(owner & mask), element(tag) {
        const auto& cls = module.classes.at(owner);
        require(!cls.enclosing && cls.attributes == 0x102001 && cls.generic && reader.type_arity(owner) == 1 &&
                t.string(t.get(2, row, 1)) == "List`1" && t.string(t.get(2, row, 2)) == "System.Collections.Generic" &&
                system_type(core, cls.base, "Object"), "unsupported list declaring type");
        TypeNode owner_argument;
        owner_argument.kind = static_cast<E>(element);
        metadata::validate_generic_constraints(core.pe, t, owner, {owner_argument});
        const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
        constexpr std::array<std::string_view, Count> names{
            "Add", "AddWithResize", "Grow", "GetNewCapacity", "set_Capacity", "TrimExcess", "EnsureCapacity",
            ".ctor", "get_Count", "get_Capacity", ""};
        constexpr std::array<uint16_t, Count> flags{
            0x1e6, 0x81, 0x83, 0x81, 0x886, 0x86, 0x86, 0x1886, 0x9e6, 0x886, 0x1886};
        const bool setter = root_id < Construct;
        const bool grows = root_id == Add || root_id == Ensure;
        for (auto i = t.get(2, row, 5); i < end; ++i) {
            const auto name = t.string(t.get(6, i, 3));
            const auto entry = std::find(names.begin(), names.end(), name);
            if (entry == names.end()) continue;
            const auto id = static_cast<size_t>(entry - names.begin());
            if (id != root_id && !(id == SetCapacity && setter) && !(id == Resize && root_id == Add) &&
                !(grows && (id == Grow || id == Capacity))) continue;
            const auto& method = definition(core, 0x06000000u | i);
            const auto sig = reader.read(method.token);
            const auto& args = sig.signature.children;
            const bool getter = id == ReadCount || id == ReadCapacity;
            const uint32_t arity = id == Construct ? root.parameter_count : getter || id == Trim ? 0u : 1u;
            require(arity <= 1, "unsupported list constructor");
            if (sig.generic_arity || sig.signature.calling_convention != 0x20 || args.size() != arity + 1u ||
                args[0].kind != (id == Capacity || id == Ensure || getter ? E::I4 : E::Void)) continue;
            if (arity && (id == Add || id == Resize ? !variable(args[1]) : args[1].kind != E::I4)) continue;
            require(!methods[id] && method.flags == flags[id] && !(method.impl_flags & ~0x0348u) &&
                    method.type == list_type && method.parameter_count == arity && !method.has_sections &&
                    core.owners.at(method.token) == owner, "invalid or ambiguous list method");
            methods[id] = &method;
        }
        require(methods[root_id] == &root && (!setter || methods[SetCapacity]) &&
                (root_id != Add || methods[Resize]) && (!grows || (methods[Grow] && methods[Capacity])),
                "incomplete list capacity declarations");

        if (root_id == Construct) {
            const auto base = cls.base & mask;
            const auto last = base == t.count(2) ? t.count(6) + 1 : t.get(2, base + 1, 5);
            for (auto i = t.get(2, base, 5); i < last; ++i) {
                if (t.string(t.get(6, i, 3)) != ".ctor") continue;
                const auto& method = definition(core, 0x06000000u | i);
                const auto sig = reader.read(method.token);
                require(!methods[ObjectCtor] && core.owners.at(method.token) == cls.base &&
                        !method.parameter_count && method.flags == flags[ObjectCtor] && !method.impl_flags &&
                        !method.local_count && !sig.generic_arity && sig.signature.calling_convention == 0x20 &&
                        sig.signature.children.size() == 1 && sig.signature.children[0].kind == E::Void,
                        "invalid Object constructor");
                methods[ObjectCtor] = &method;
            }
            require(methods[ObjectCtor], "missing Object constructor");
        }

        // Match the full instance layout. Static empty storage never aliases
        // an instance field, even though its signature matches _items.
        constexpr std::array<std::string_view, 4> names_by_field{"_items", "_size", "_version", "s_emptyArray"};
        const auto field_end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
        size_t index = 0;
        for (auto i = t.get(2, row, 4); i < field_end; ++i) {
            const auto name = t.string(t.get(4, i, 1));
            const auto attr = t.get(4, i, 0);
            if ((attr & 0x10u) && name != names_by_field.back()) continue;
            const auto token = 0x04000000u | i;
            const auto field = reader.read_field(token);
            require(index < fields.size() && name == names_by_field[index] &&
                    attr == (index == 3 ? 0x31u : 3u) && core.owners.at(token) == owner &&
                    (index == 0 || index == 3 ? array(field.type) : field.type.kind == E::I4),
                    "list storage field mismatch");
            fields[index++] = token;
        }
        require(index == fields.size(), "incomplete list layout");
    }

    uint32_t member(uint32_t token) const {
        const auto rid = token & mask;
        require(token >> 24 == 10, "expected list MemberRef");
        const auto parent = t.get(10, rid, 0);
        require((parent & 7u) == 4, "expected constructed List<T>");
        const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {1, 0});
        const auto& parts = spec.type.children;
        require(spec.type.kind == E::GenericInst && parts.size() == 2 && parts[0].kind == E::Class &&
                parts[0].type_token == owner && variable(parts[1]), "wrong list generic owner");
        return rid;
    }

    bool same_signature(metadata::FileRange left, metadata::FileRange right) const {
        const auto* data = core.image.bytes.data();
        return left.size == right.size && std::equal(data + left.offset, data + left.offset + left.size,
                                                     data + right.offset);
    }

    // The closed list store represents an empty array by zero backing slots.
    // Prove that the only static initialization is new T[0] into this exact
    // field before projecting it. This check is not a dynamic .cctor event.
    size_t empty_initializer() const {
        const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
        const Method* initializer = nullptr;
        for (auto i = t.get(2, row, 5); i < end; ++i) {
            if (t.string(t.get(6, i, 3)) != ".cctor") continue;
            require(!initializer, "ambiguous list initializer");
            initializer = &definition(core, 0x06000000u | i);
        }
        require(initializer && initializer->flags == 0x1891 && !initializer->impl_flags &&
                initializer->type == list_type && core.owners.at(initializer->token) == owner &&
                !initializer->parameter_count && !initializer->local_count && !initializer->local_signature &&
                !initializer->has_sections && initializer->il_size <= max_body, "invalid list initializer");
        const auto& method = *initializer;
        const auto sig = reader.read(method.token);
        const auto header = core.pe.method_body(method.rva, t.offset(6, method.token & mask, 0),
                                                {t.count(1), t.count(2), t.count(27)});
        require(!sig.generic_arity && !sig.signature.calling_convention && sig.signature.children.size() == 1 &&
                sig.signature.children[0].kind == E::Void && !header.has_sections && !header.local_signature &&
                header.il.offset == method.il_offset && header.il.size == method.il_size &&
                header.max_stack == method.max_stack && method.max_stack >= 1 && method.max_stack <= max_stack,
                "unsupported list initializer frame");
        Function fn;
        fn.origin = &core.image;
        fn.owner = owner;
        fn.method = &method;
        decode(core, fn);
        const auto& code = fn.code;
        require(code.size() == 4 && code[0].op == 0x16 && code[1].op == 0x8d &&
                code[2].op == 0x80 && code[3].op == 0x2a, "unsupported list static initialization");
        for (const auto& ins : code) {
            require(!ins.constraint && !ins.tail && !ins.alignment && !ins.read_only && !ins.is_volatile,
                    "unexpected list initializer prefix");
        }
        const auto array_element = metadata::read_type_spec(core.pe, t, code[1].operand, {1, 0});
        const auto ref = member(code[2].operand);
        const auto field_row = fields[static_cast<size_t>(Field::Empty)] & mask;
        require(variable(array_element.type) && t.string(t.get(10, ref, 1)) == t.string(t.get(4, field_row, 1)) &&
                same_signature(t.blob(t.get(10, ref, 2)), t.blob(t.get(4, field_row, 2))),
                "invalid list empty array");
        return method.il_size;
    }

    Edge field(const Instruction& ins, Body body) const {
        const auto rid = member(ins.operand);
        const auto name = t.string(t.get(10, rid, 1));
        for (size_t i = 0; i < fields.size(); ++i) {
            const auto field_row = fields[i] & mask;
            if (name != t.string(t.get(4, field_row, 1))) continue;
            const auto id = static_cast<Field>(i);
            require(same_signature(t.blob(t.get(10, rid, 2)), t.blob(t.get(4, field_row, 2))) &&
                    ((ins.op == 0x7e) == (id == Field::Empty)) &&
                    (id != Field::Version || body == Add) &&
                    (id != Field::Empty || body == SetCapacity || body == Construct), "wrong list field projection");
            if (ins.op == 0x7d) {
                require(id == Field::Items ? body == SetCapacity || body == Construct : body == Add || body == Resize,
                        "unapproved list field store");
            }
            return {Count, id, nullptr};
        }
        throw metadata::ParseError{5, 0, "unknown List<T> field"};
    }

    Edge call(const Instruction& ins, Body body) const {
        if (ins.operand >> 24 == 10) {
            const auto rid = member(ins.operand);
            for (auto id : {Resize, Grow, Capacity, SetCapacity}) {
                if (!methods[id]) continue;
                const auto& child = *methods[id];
                if (t.string(t.get(10, rid, 1)) != child.name) continue;
                require(((body == Add && id == Resize) || (body == Resize && id == Grow) ||
                         (body == Grow && (id == Capacity || id == SetCapacity)) ||
                         (body == Trim && id == SetCapacity) || (body == Ensure && id == Grow)) &&
                        same_signature(t.blob(t.get(10, rid, 2)), {child.signature_offset, child.signature_size}),
                        "unexpected nested list signature");
                return {id, Field::Items, &child};
            }
        }
        if (body == Construct && ins.operand == methods[ObjectCtor]->token)
            return {ObjectCtor, Field::Items, methods[ObjectCtor]};
        require((body == SetCapacity || body == Ensure || body == Construct) &&
                ins.operand >> 24 == 6, "unbound list dependency");
        const auto& child = definition(core, ins.operand);
        const auto type = core.owners.at(child.token);
        const auto tree = reader.read(child.token);
        const auto& args = tree.signature.children;
        require(linked_static_body(child) && !tree.generic_arity && !tree.signature.calling_convention &&
                args.size() == child.parameter_count + 1u && args[0].kind == E::Void,
                "invalid list service declaration");
        if (body == SetCapacity && system_type(core, type, "Array") && child.name == "Copy" && child.flags == 0x96 &&
            args.size() == 4 && args[1].kind == E::Class && args[2].kind == E::Class &&
            args[1].type_token == type && args[2].type_token == type && args[3].kind == E::I4) {
            return {Copy, Field::Items, &child};
        }
        require(system_type(core, type, "ThrowHelper") && child.name == "ThrowArgumentOutOfRangeException" &&
                child.flags == 0x93 && args.size() == 3 && args[1].kind == E::ValueType &&
                args[2].kind == E::ValueType && system_type(core, args[1].type_token, "ExceptionArgument") &&
                system_type(core, args[2].type_token, "ExceptionResource") &&
                system_type(core, core.classes.at(args[1].type_token).base, "Enum") &&
                system_type(core, core.classes.at(args[2].type_token).base, "Enum"), "unexpected list service");
        return {Throw, Field::Items, &child};
    }

    void bind(Body id, Bound& result) const {
        const auto& method = *methods[id];
        const auto header = core.pe.method_body(method.rva, t.offset(6, method.token & mask, 0),
                                                {t.count(1), t.count(2), t.count(27)});
        require(!header.has_sections && header.il.offset == method.il_offset &&
                header.il.size == method.il_size && method.il_size <= max_body &&
                header.local_signature == method.local_signature && header.max_stack == method.max_stack &&
                method.max_stack <= max_stack && method.local_count <= 2, "unsupported list frame");
        auto& fn = result.fn;
        fn.method = &method;
        fn.origin = &core.image;
        fn.owner = core.owners.at(method.token);
        fn.signature.instance = true;
        if (id == Capacity || id == Ensure || id == ReadCount || id == ReadCapacity)
            fn.signature.result = {Kind::I32};
        if (method.parameter_count) {
            const auto value = closed_list_value_kind(element);
            require(value != Kind::Void, "unsupported list value type");
            fn.signature.parameters.push_back({id == Add || id == Resize ? value : Kind::I32});
        }
        if (method.local_signature) {
            const auto blob = t.blob(t.get(17, method.local_signature & mask, 0));
            const auto locals = metadata::decode_local_signature_tree(core.image.bytes.data() + blob.offset,
                blob.size, blob.offset, {t.count(2), t.count(1), 1, 0});
            for (const auto& local : locals) {
                require(local.kind == E::I4 || array(local), "unsupported list local");
                fn.locals.push_back({array(local) ? Kind::LinkedI32Array : Kind::I32});
            }
        }
        require(fn.locals.size() == method.local_count, "list local count mismatch");
        decode(core, fn);
        if (id == ObjectCtor) require(fn.code.size() == 1 && fn.code[0].op == 0x2a, "invalid Object ctor body");
        std::array<bool, Throw + 1> called{};
        for (const auto& ins : fn.code) {
            Edge edge;
            require(!ins.constraint && !ins.tail && !ins.alignment && !ins.read_only && !ins.is_volatile,
                    "unexpected List<T> prefix");
            if (ins.op == 0x28) {
                edge = call(ins, id);
                require(!called[edge.callee], "duplicate list dependency edge");
                called[edge.callee] = true;
            }
            else if (ins.op == 0x7b || ins.op == 0x7d || ins.op == 0x7e) edge = field(ins, id);
            else if (ins.op == 0x8d || ins.op == 0xa4) {
                const auto type = metadata::read_type_spec(core.pe, t, ins.operand, {1, 0});
                require(variable(type.type) && (ins.op == 0x8d ? id == SetCapacity || id == Construct : id == Add || id == Resize),
                        "unexpected list array element");
            }
            result.edges.push_back(edge);
        }
        if (id == Construct) require(called[ObjectCtor], "missing Object ctor call");
    }
};

struct LinkedListAdd::Execution {
    const LinkedListAdd& plan;
    ListAddStorage* storage;
    const interp::Options* options;
    Trace* trace = nullptr;
    uint64_t steps = 0;
    std::vector<int32_t> replacement{};
    bool replaced = false;

    enum class Tag : uint8_t { Unset, This, Int, Wide, Double, Length, Items, Fresh, Empty, Element };
    struct Slot {
        Tag tag = Tag::Unset;
        uint64_t bits = 0;
        uint32_t word() const { return static_cast<uint32_t>(bits); }
    };
    struct Frame {
        bool reached = false;
        size_t depth = 0;
        std::array<Slot, max_stack> stack{};
        std::array<Slot, 2> locals{};
    };

    // During binding visit both successors of every conditional. Only
    // forward edges are allowed, so incoming frames are final at each pc.
    uint32_t run(Body id, uint64_t arg, uint32_t depth) {
        const auto words = closed_list_words(plan.element_);
        require(words == 1 || words == 2, "unsupported list element width");
        const auto item_tag = plan.element_ == 8 ? Tag::Int : Tag::Element;
        const auto& bound = plan.bodies_[id];
        const auto& fn = bound.fn;
        const auto& method = *fn.method;
        uint32_t il = 0;
        const auto fail_at = [&](int32_t status, const char* reason) {
            throw ir::Error{status, method.token, il, reason, fn.origin};
        };
        const auto check = [&](bool ok) {
            if (!ok) fail_at(3, "invalid list IL stack or storage");
        };
        const bool verify = !options;
        Frame frame;
        frame.reached = true;
        std::vector<Frame> incoming;
        if (verify) {
            incoming.resize(fn.code.size());
            incoming.at(0) = frame;
        } else {
            if (depth > options->max_depth) fail_at(7, "list call depth");
            if (options->on_enter) options->on_enter(options->user, method, depth);
        }
        const auto merge = [&](uint32_t next) {
            check(next < incoming.size());
            auto& dest = incoming[next];
            if (!dest.reached) {
                dest = frame;
                return;
            }
            check(frame.depth == dest.depth);
            for (size_t i = 0; i < frame.depth; ++i) check(frame.stack[i].tag == dest.stack[i].tag);
            for (size_t i = 0; i < frame.locals.size(); ++i) {
                if (frame.locals[i].tag != dest.locals[i].tag) dest.locals[i] = {};
            }
        };
        const auto push = [&](Tag tag, uint64_t bits = 0) {
            check(tag != Tag::Unset && frame.depth < method.max_stack);
            frame.stack[frame.depth++] = {tag, bits};
        };
        const auto pop = [&](Tag tag) {
            check(frame.depth && frame.stack[frame.depth - 1].tag == tag);
            return frame.stack[--frame.depth];
        };
        const auto integer = [&]() { return pop(Tag::Int).word(); };
        uint32_t pc = 0;
        while (pc < fn.code.size()) {
            const auto& ins = fn.code[pc];
            const auto& edge = bound.edges[pc];
            il = ins.il;
            if (verify) {
                frame = incoming[pc];
                check(frame.reached);
            } else {
                if (steps >= options->budget) fail_at(7, "list instruction budget");
                ++steps;
            }
            ++pc;
            bool next = true;
            const auto branch = [&](bool take) {
                if (ins.target < pc) fail_at(5, "list backedge");
                if (verify) merge(ins.target);
                else if (take) pc = ins.target;
            };
            const auto op = ins.op;
            const auto field = edge.field;
            if (!verify && !storage) {
                if (op == 0x7b || op == 0x7d) fail_at(6, "System.NullReferenceException");
                // All supported array operations require a field load first.
                if (op == 0x7e || op == 0x8d || op == 0x8e || op == 0xa4 || edge.callee == Copy)
                    fail_at(5, "list array operation before field access");
            }
            switch (op) {
            case 0x00: break;
            case 0x02: push(Tag::This); break;
            case 0x03:
                check(method.parameter_count == 1);
                push(id == Add || id == Resize ? item_tag : Tag::Int, arg);
                break;
            case 0x06: case 0x07: {
                const auto local = frame.locals[ins.operand];
                push(local.tag, local.bits);
                break;
            }
            case 0x0a: case 0x0b: {
                check(frame.depth != 0);
                const auto value = frame.stack[--frame.depth];
                check(fn.locals[ins.operand].kind == Kind::I32 ? value.tag == Tag::Int :
                      value.tag == Tag::Items || value.tag == Tag::Fresh);
                frame.locals[ins.operand] = value;
                break;
            }
            case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
            case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                push(Tag::Int, ins.operand);
                break;
            case 0x23: push(Tag::Double, ins.wide); break;
            case 0x6c: {
                const auto converted = numeric::float_unary(op, {numeric::FloatKind::I32, integer()});
                check(converted.status == 0);
                push(Tag::Double, converted.value.bits);
                break;
            }
            case 0x58: case 0x5a: {
                if (frame.depth && frame.stack[frame.depth - 1].tag == Tag::Double) {
                    const auto right = pop(Tag::Double).bits;
                    const auto left = pop(Tag::Double).bits;
                    const auto product = numeric::float_binary(op, {numeric::FloatKind::F64, left},
                                                              {numeric::FloatKind::F64, right});
                    check(product.status == 0);
                    push(Tag::Double, product.value.bits);
                    break;
                }
                const auto b = integer();
                const auto a = integer();
                push(Tag::Int, op == 0x58 ? a + b : a * b);
                break;
            }
            case 0x69:
                if (frame.depth && frame.stack[frame.depth - 1].tag == Tag::Double) {
                    const auto converted = numeric::float_unary(op, {numeric::FloatKind::F64, pop(Tag::Double).bits});
                    check(converted.status == 0);
                    push(Tag::Int, converted.value.bits);
                } else {
                    push(Tag::Int, pop(Tag::Length).word());
                }
                break;
            case 0x6a: push(Tag::Wide, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(integer())))); break;
            case 0x6e: push(Tag::Wide, integer()); break;
            case 0x2b: case 0x38: branch(true); next = false; break;
            case 0x2c: case 0x39: branch(!pop(Tag::Length).bits); break;
            case 0x2d: check(id == Construct); branch(integer() != 0); break;
            case 0x2e: case 0x2f: case 0x31: case 0x34: {
                check(frame.depth != 0);
                if (frame.stack[frame.depth - 1].tag == Tag::Wide) {
                    check(op == 0x31);
                    const auto right = static_cast<int64_t>(pop(Tag::Wide).bits);
                    branch(static_cast<int64_t>(pop(Tag::Wide).bits) <= right);
                } else {
                    const auto right = integer();
                    const auto left = integer();
                    const auto a = static_cast<int32_t>(left);
                    const auto b = static_cast<int32_t>(right);
                    branch(op == 0x34 ? left >= right : op == 0x2e ? a == b : op == 0x2f ? a >= b : a <= b);
                }
                break;
            }
            case 0x7b:
                pop(Tag::This);
                if (field == Field::Items) push(Tag::Items, replaced);
                else push(Tag::Int, verify ? 0 : field == Field::Size ? storage->count : storage->version);
                break;
            case 0x7e:
                // s_emptyArray is the verified, closed zero-length backing.
                // Only its store is supported. No allocation is charged here.
                if (!verify) check(plan.initializer_bytes_ && !storage->count && replacement.empty());
                push(Tag::Empty);
                break;
            case 0x7d:
                if (field == Field::Items) {
                    check(frame.depth != 0);
                    const auto tag = frame.stack[frame.depth - 1].tag;
                    check(tag == Tag::Fresh || tag == Tag::Empty);
                    pop(tag);
                    pop(Tag::This);
                    if (!verify) {
                        check(!replaced && replacement.size() / words >= storage->count);
                        const auto capacity = static_cast<uint32_t>(replacement.size());
                        const auto credit = ListArrayViews::replace(storage->views, storage->data, replacement);
                        storage->allocated = storage->allocated - credit + capacity;
                        storage->capacity = capacity;
                        storage->array_key = 0;
                        replaced = true;
                    }
                } else {
                    const auto value = integer();
                    pop(Tag::This);
                    if (!verify && field == Field::Size) {
                        check(value <= storage->capacity / words);
                        storage->count = value;
                    } else if (!verify) storage->version = value;
                }
                break;
            case 0x8e:
                check(pop(Tag::Items).bits == static_cast<uint64_t>(replaced));
                push(Tag::Length, verify ? 0 : storage->capacity / words);
                break;
            case 0x8d: {
                const auto count = integer();
                if (!verify) {
                    check(!replaced && replacement.empty());
                    const auto credit = ListArrayViews::credit(storage->views, storage->capacity);
                    if (count > (storage->item_limit - storage->allocated + credit) / words) {
                        fail_at(7, "list storage limit");
                    }
                    try {
                        replacement.resize(count * words);
                    } catch (const std::bad_alloc&) {
                        fail_at(7, "list allocation failed");
                    }
                }
                push(Tag::Fresh);
                break;
            }
            case 0xa4: {
                const auto item = pop(item_tag).bits;
                const auto index = integer();
                check(pop(Tag::Items).bits == static_cast<uint64_t>(replaced));
                if (!verify) {
                    check(index < storage->data.size() / words);
                    if (words == 2) {
                        std::memcpy(storage->data.data() + index * words, &item, sizeof(item));
                    } else storage->data[index] = static_cast<int32_t>(item);
                }
                break;
            }
            case 0x28: {
                const auto record = [&](const char* event) {
                    if (trace) trace->at(trace->used++) = {&method, &ins, edge.method, event};
                };
                const auto finish = [&](const interp::Result& outcome) {
                    steps = outcome.steps;
                    if (outcome.status) {
                        check(outcome.method && outcome.image == fn.origin);
                        throw ir::Error{outcome.status, outcome.method->token, outcome.il_offset,
                                        outcome.reason, outcome.image};
                    }
                };
                if (edge.callee == Copy) {
                    const auto count = integer();
                    pop(Tag::Fresh);
                    check(pop(Tag::Items).bits == static_cast<uint64_t>(replaced));
                    if (!verify) {
                        check(!replaced && count <= storage->data.size() / words && count <= replacement.size() / words);
                        interp::Result outcome;
                        outcome.steps = steps;
                        plan.boundary_.copy(method, ins, storage->data, replacement, count, depth,
                                            outcome, *options, trace, words, plan.element_ == 14);
                        finish(outcome);
                    }
                } else if (edge.callee == Throw) {
                    const auto resource = integer();
                    const auto argument = integer();
                    if (!verify) {
                        // Growth only calls the setter after validating its minimum.
                        // The external caller's own range error is a separate edge.
                        if (id != plan.root_) fail_at(5, "unexpected nested list range failure");
                        interp::Result outcome;
                        outcome.steps = steps;
                        plan.boundary_.raise(method, ins, argument, resource, depth, outcome, *options, trace);
                        finish(outcome);
                        fail_at(3, "list throw helper returned");
                    }
                } else {
                    const auto value = edge.callee == ObjectCtor ? uint64_t{0} :
                                       edge.callee == Resize ? pop(item_tag).bits : integer();
                    pop(Tag::This);
                    uint32_t result = 0;
                    if (!verify) {
                        if (depth >= options->max_depth) fail_at(7, "list call depth");
                        const ir::Instruction call{ir::Op::Call, il, 0, 0, edge.method->parameter_count,
                                                   edge.callee, ins.operand};
                        if (options->on_safepoint) options->on_safepoint(options->user, method, call, depth);
                        if (options->on_call) options->on_call(options->user, method, call, *edge.method);
                        record("enter");
                        result = run(edge.callee, value, depth + 1);
                        record("return");
                    }
                    if (edge.callee == Capacity) push(Tag::Int, result);
                }
                break;
            }
            case 0x2a: {
                const auto result = fn.signature.result.kind == Kind::I32 ? integer() : 0u;
                check(!frame.depth);
                if (!verify) return result;
                next = false;
                break;
            }
            default: fail_at(5, "unsupported list instruction");
            }
            if (verify && next) merge(pc);
        }
        if (!verify) fail_at(3, "missing list return");
        return 0;
    }
};

LinkedListAdd::LinkedListAdd(const Module& core, const LinkedTarget& closed, Entry entry)
    : root_(entry == Entry::Trim ? Trim : entry == Entry::Ensure ? Ensure :
            entry == Entry::Set ? SetCapacity : entry == Entry::Construct ? Construct :
            entry == Entry::ReadCount ? ReadCount : entry == Entry::ReadCapacity ? ReadCapacity : Add) {
    require(linked_core_module(core) && closed.image == &core.image && !closed.inherited && closed.method &&
            &definition(core, closed.method->token) == closed.method && closed.arguments.declaring.size() == 1 &&
            closed.arguments.method.empty() && closed.arguments.enum_types.empty(), "invalid list closure");
    element_ = closed.arguments.declaring.front();
    require((element_ == 8 && (root_ < Construct || root_ == ReadCount)) ||
            closed_list_kind(element_) != Kind::Void,
            "unsupported list operation");
    const Binder binder(core, *closed.method, root_, element_);
    if (root_ == Trim || root_ == SetCapacity || root_ == Construct)
        initializer_bytes_ = binder.empty_initializer();
    for (auto id : {Add, Resize, Grow, Capacity, SetCapacity, Trim, Ensure,
                    Construct, ReadCount, ReadCapacity, ObjectCtor}) {
        if (!binder.methods[id]) continue;
        auto& body = bodies_[id];
        binder.bind(id, body);
        Execution{*this, nullptr, nullptr}.run(id, 0, 1);
        const auto& code = body.fn.code;
        for (size_t index = 0; index < code.size(); ++index) {
            const auto& edge = body.edges[index];
            if (edge.callee == Copy) {
                boundary_.bind_copy(core, *body.fn.method, code[index], *edge.method, element_ == 14);
            } else if (id == root_ && edge.callee == Throw) {
                const auto constant = [](const Instruction& ins) { return ins.op >= 0x15 && ins.op <= 0x20; };
                require(index >= 2 && constant(code[index - 2]) && constant(code[index - 1]),
                        "missing list capacity range selectors");
                boundary_.bind_range(core, *body.fn.method, code[index], *edge.method,
                                     code[index - 2].operand, code[index - 1].operand);
            }
        }
    }
    require((root_ != SetCapacity && root_ != Ensure && !(root_ == Construct && target().parameter_count)) ||
            boundary_.failure(), "missing list capacity failure");
}

interp::Result LinkedListAdd::execute(ListAddStorage storage, uint64_t item, const interp::Options& options,
                                     Trace* trace) const {
    return run_entry(&storage, item, options, trace, root_, 1);
}

interp::Result LinkedListAdd::execute_null(uint64_t item, const interp::Options& options, Trace* trace) const {
    return run_entry(nullptr, item, options, trace, root_, 1);
}

interp::Result LinkedListAdd::run_entry(ListAddStorage* receiver, uint64_t item, const interp::Options& options,
                                       Trace* trace, Body start, uint32_t depth) const {
    require(start == root_ || (root_ == Add && start == Grow), "invalid nested list growth");
    if (trace && depth == 1) trace->used = 0;
    Execution execution{*this, receiver, &options, trace};
    interp::Result result;
    try {
        if (receiver) {
            const auto& storage = *receiver;
            const auto words = closed_list_words(element_);
            if (!words || !storage.array_backed || storage.element != element_ || storage.data.size() != storage.capacity ||
                storage.capacity % words || storage.count > storage.capacity / words ||
                (constructs() && (storage.capacity || storage.count || storage.version)) ||
                storage.capacity > storage.allocated ||
                storage.allocated > storage.item_limit || storage.item_limit > 1u << 20 ||
                &storage.count == &storage.version || &storage.count == &storage.capacity ||
                &storage.capacity == &storage.version || &storage.allocated == &storage.version ||
                &storage.allocated == &storage.count || &storage.allocated == &storage.capacity) {
                throw ir::Error{3, target().token, 0, "invalid list receiver", bodies_[root_].fn.origin};
            }
        }
        result.value = static_cast<int32_t>(execution.run(start, item, depth));
    } catch (const ir::Error& error) {
        result.status = error.status;
        result.reason = error.reason;
        result.image = error.image;
        result.method = &error.image->methods.at((error.token & mask) - 1);
        result.il_offset = error.il_offset;
    }
    result.steps = execution.steps;
    return result;
}

}  // namespace novaclr::vm::typed

#include "vm/typed/linked_stack.inc"

#include "vm/typed/linked_bit_array.inc"

#include "vm/typed/linked_math_helpers.inc"
