#include "vm/typed/linked_list_span.h"

#include "metadata/generic_constraints.h"
#include "vm/typed/list_value.h"
#include "vm/typed/storage.h"

#include <algorithm>
#include <array>
#include <string_view>

namespace novaclr::vm::typed {
namespace {
using E = metadata::ElementType;
using metadata::TypeNode;
constexpr uint32_t mask = 0xffffff;
constexpr metadata::GenericScope scope{0, 1};

void require(bool ok, const char* reason) {
    if (!ok) throw metadata::ParseError{5, 0, reason};
}

bool variable(const TypeNode& node) {
    return node.kind == E::MethodVar && !node.variable;
}

bool variable_array(const TypeNode& node) {
    return node.kind == E::SzArray && node.children.size() == 1 && variable(node.children[0]);
}

bool constructed(const TypeNode& type, E kind, uint32_t token) {
    return type.kind == E::GenericInst && type.children.size() == 2 && type.children[0].kind == kind &&
           type.children[0].type_token == token && variable(type.children[1]);
}

const Method& definition(const Module& core, uint32_t token, std::string_view owner, std::string_view name) {
    const auto row = token & mask;
    require((token >> 24) == 6 && row && row <= core.image.methods.size(), "invalid span MethodDef");
    const auto& method = core.image.methods[row - 1];
    require(method.token == token && method.type == owner && method.name == name && linked_static_body(method) &&
            !core.classes.at(core.owners.at(token)).enclosing, "unexpected span service method");
    return method;
}

bool same_blob(const Image& image, metadata::FileRange a, metadata::FileRange b) {
    const auto* bytes = image.bytes.data();
    return a.size == b.size && std::equal(bytes + a.offset, bytes + a.offset + a.size, bytes + b.offset);
}
}  // namespace

LinkedListSpan::LinkedListSpan(const Module& core, const LinkedTarget& closed) {
    require(linked_core_module(core) && closed.image == &core.image && closed.method && !closed.inherited &&
            closed.arguments == LinkedArguments{{}, {8}}, "expected AsSpan<Int32>");
    const auto& method = definition(core, closed.method->token,
                                    "System.Runtime.InteropServices.CollectionsMarshal", "AsSpan");
    const auto& t = core.tables;
    require(&method == closed.method && method.flags == 0x96 && method.parameter_count == 1 &&
            !method.has_sections && method.local_count == 3 && method.local_signature >> 24 == 17 &&
            method.max_stack <= 8 && method.il_size <= 256, "invalid AsSpan body");
    const auto header = core.pe.method_body(method.rva, t.offset(6, method.token & mask, 0),
                                             {t.count(1), t.count(2), t.count(27)});
    require(!header.has_sections && header.il.offset == method.il_offset && header.il.size == method.il_size &&
            header.local_signature == method.local_signature && header.max_stack == method.max_stack,
            "AsSpan method header mismatch");
    metadata::MethodSignatureReader reader(core.pe, t);
    const auto sig = reader.read(method.token);
    const auto& args = sig.signature.children;
    require(sig.generic_arity == 1 && sig.signature.calling_convention == 0x10 && args.size() == 2 &&
            !args[0].children.empty() && !args[1].children.empty(), "invalid AsSpan signature");
    const auto span = args[0].children[0].type_token;
    const auto list = args[1].children[0].type_token;
    TypeNode integer;
    integer.kind = E::I4;
    const auto owner = [&](uint32_t token, std::string_view ns, std::string_view name) {
        const auto row = token & mask;
        require(token >> 24 == 2 && row && row <= t.count(2) && !core.classes.at(token).enclosing &&
                reader.type_arity(token) == 1 && t.string(t.get(2, row, 1)) == name &&
                t.string(t.get(2, row, 2)) == ns, "wrong AsSpan type");
        metadata::validate_generic_constraints(core.pe, t, token, {integer});
    };
    owner(span, "System", "Span`1");
    owner(list, "System.Collections.Generic", "List`1");
    require(constructed(args[0], E::ValueType, span) && constructed(args[1], E::Class, list),
            "invalid AsSpan generic arguments");
    metadata::validate_generic_method_constraints(core.pe, t, method.token, {}, {integer});
    const auto blob = t.blob(t.get(17, method.local_signature & mask, 0));
    const auto locals = metadata::decode_local_signature_tree(core.image.bytes.data() + blob.offset, blob.size,
                                                               blob.offset, {t.count(2), t.count(1), 0, 1});
    require(locals.size() == 3 && constructed(locals[0], E::ValueType, span) &&
            locals[1].kind == E::I4 && variable_array(locals[2]), "invalid AsSpan locals");
    body_.origin = &core.image;
    body_.owner = core.owners.at(method.token);
    body_.method = &method;
    decode(core, body_);
    for (const auto& ins : body_.code) {
        require(!ins.tail && !ins.constraint && !ins.read_only && !ins.alignment && !ins.is_volatile,
                "unsupported AsSpan prefix");
        const auto token = ins.operand;
        Edge edge = Edge::None;
        if (ins.op == 0xfe15) {
            const auto spec = metadata::read_type_spec(core.pe, t, token, scope);
            require(constructed(spec.type, E::ValueType, span), "wrong AsSpan initobj");
        } else if (ins.op == 0x7b || ins.op == 0x73) {
            require(token >> 24 == 10, "expected AsSpan MemberRef");
            const auto row = token & mask;
            const auto parent = t.get(10, row, 0);
            require((parent & 7) == 4, "wrong AsSpan owner encoding");
            const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), scope);
            const auto name = t.string(t.get(10, row, 1));
            const auto signature = t.blob(t.get(10, row, 2));
            const bool field = ins.op == 0x7b;
            const auto type = field ? list : span;
            require(constructed(spec.type, field ? E::Class : E::ValueType, type),
                    "wrong AsSpan member receiver");
            const auto rid = type & mask;
            const unsigned table = field ? 4 : 6;
            const unsigned column = field ? 4 : 5;
            const auto end = rid == t.count(2) ? t.count(table) + 1 : t.get(2, rid + 1, column);
            unsigned matches = 0;
            for (auto i = t.get(2, rid, column); i < end; ++i) {
                if (t.string(t.get(table, i, field ? 1 : 3)) != name ||
                    !same_blob(core.image, signature, t.blob(t.get(table, i, field ? 2 : 4)))) continue;
                ++matches;
                if (field) {
                    const auto value = reader.read_field(0x04000000u | i).type;
                    require(t.get(4, i, 0) == 3, "wrong AsSpan field visibility");
                    if (name == "_size" && value.kind == E::I4) edge = Edge::Size;
                    if (name == "_items" && value.kind == E::SzArray && value.children.size() == 1 &&
                        value.children[0].kind == E::Var && !value.children[0].variable) edge = Edge::Items;
                } else {
                    const auto ctor = reader.read(0x06000000u | i);
                    const auto& slots = ctor.signature.children;
                    require(name == ".ctor" && !ctor.generic_arity && ctor.signature.calling_convention == 0x20 &&
                            slots.size() == 3 && slots[0].kind == E::Void && slots[1].kind == E::ByRef &&
                            slots[1].children.size() == 1 && slots[1].children[0].kind == E::Var &&
                            !slots[1].children[0].variable && slots[2].kind == E::I4,
                            "wrong Span reference constructor");
                    edge = Edge::Constructor;
                }
            }
            require(matches == 1 && edge != Edge::None, "unbound AsSpan member");
        } else if (ins.op == 0x28 && token >> 24 == 43) {
            const auto spec = metadata::read_method_spec(core.pe, t, token, scope);
            require(spec.arguments.size() == 1 && variable(spec.arguments[0]), "wrong array reference argument");
            const auto& ref = definition(core, spec.method_token,
                                         "System.Runtime.InteropServices.MemoryMarshal", "GetArrayDataReference");
            const auto shape = reader.read(ref.token);
            const auto& slots = shape.signature.children;
            require(ref.flags == 0x96 && shape.generic_arity == 1 && shape.signature.calling_convention == 0x10 &&
                    slots.size() == 2 && slots[0].kind == E::ByRef && slots[0].children.size() == 1 &&
                    variable(slots[0].children[0]) && variable_array(slots[1]), "wrong array reference signature");
            metadata::validate_generic_method_constraints(core.pe, t, ref.token, {}, {integer});
            edge = Edge::DataReference;
        } else if (ins.op == 0x28) {
            const auto& helper = definition(core, token, "System.ThrowHelper",
                                             "ThrowInvalidOperationException_ConcurrentOperationsNotSupported");
            const auto shape = reader.read(helper.token);
            require(!shape.generic_arity && !shape.signature.calling_convention &&
                    shape.signature.children.size() == 1 && shape.signature.children[0].kind == E::Void,
                    "wrong AsSpan throw helper");
            edge = Edge::Throw;
        }
        edges_.push_back(edge);
    }

    // The only admissible branches inspect null and the two field lengths.
    // Check all three outcomes before a projection can observe mutable storage.
    std::vector<bool> visited(body_.code.size());
    for (unsigned path = 0; path != 3; ++path) {
        uint64_t limit = body_.code.size();
        run(nullptr, path, limit, &visited, path == 2);
    }
    require(std::find(visited.begin(), visited.end(), false) == visited.end(), "unverified AsSpan block");
}

SpanView LinkedListSpan::run(IntLists* lists, uint32_t id, uint64_t& fuel, std::vector<bool>* visited,
                             bool inconsistent) const {
    enum class Tag { Unknown, Address, List, Size, Array, UnsignedLength, Length, Reference, Span };
    struct Slot {
        Tag tag = Tag::Unknown;
        uint32_t bits = 0;
    };
    std::array<Slot, 8> stack{};
    std::array<Slot, 3> locals{};
    size_t depth = 0;
    bool checked_null = false, checked_size = false, created = false;
    uint32_t pc = 0, il = 0;
    const auto check = [&](bool ok) {
        if (!ok) throw ir::Error{3, target().token, il, "invalid AsSpan frame", body_.origin};
    };
    const auto push = [&](Tag tag, uint32_t bits = 0) {
        check(depth < target().max_stack && tag != Tag::Unknown);
        stack[depth++] = {tag, bits};
    };
    const auto pop = [&](Tag tag) {
        check(depth && stack[depth - 1].tag == tag);
        return stack[--depth].bits;
    };
    while (pc < body_.code.size()) {
        const auto& ins = body_.code[pc];
        const auto edge = edges_[pc];
        il = ins.il;
        if (!fuel) throw ir::Error{7, target().token, il, "AsSpan instruction limit", body_.origin};
        --fuel;
        if (visited) (*visited)[pc] = true;
        ++pc;
        switch (ins.op) {
        case 0x00: break;
        case 0x02: push(Tag::List, id); break;
        case 0x12:
            check(ins.operand == 0);
            push(Tag::Address);
            break;
        case 0xfe15:
            pop(Tag::Address);
            check(!created);
            locals[0] = {Tag::Span, 0};
            break;
        case 0x06: case 0x07: case 0x08: {
            const auto local = locals.at(ins.operand);
            push(local.tag, local.bits);
            break;
        }
        case 0x0a: case 0x0b: case 0x0c: {
            constexpr Tag tags[]{Tag::Span, Tag::Size, Tag::Array};
            check(ins.operand < 3);
            const auto tag = tags[ins.operand];
            locals[ins.operand] = {tag, pop(tag)};
            break;
        }
        case 0x2c: case 0x39:
            check(!checked_null && ins.target >= pc);
            checked_null = true;
            if (!pop(Tag::List)) pc = ins.target;
            break;
        case 0x7b:
            check(pop(Tag::List) && checked_null);
            if (edge == Edge::Size) push(Tag::Size, lists ? static_cast<uint32_t>(lists->length(id)) : 1);
            else push(Tag::Array, id);
            break;
        case 0x8e:
            check(pop(Tag::Array) == id);
            push(Tag::UnsignedLength, lists ? static_cast<uint32_t>(lists->items(id).size()) :
                                              (inconsistent ? 0u : 1u));
            break;
        case 0x69: push(Tag::Length, pop(Tag::UnsignedLength)); break;
        case 0x36: case 0x43: {
            check(!checked_size && ins.target >= pc);
            checked_size = true;
            const auto right = pop(Tag::Length);
            if (pop(Tag::Size) <= right) pc = ins.target;
            break;
        }
        case 0x28:
            if (edge == Edge::Throw) {
                check(checked_size && inconsistent && !depth);
                return {};
            }
            check(edge == Edge::DataReference && checked_size && pop(Tag::Array) == id);
            push(Tag::Reference, id);
            break;
        case 0x73: {
            const auto size = pop(Tag::Size);
            check(!created && edge == Edge::Constructor && pop(Tag::Reference) == id);
            created = true;
            push(Tag::Span, size);
            break;
        }
        case 0x2a: {
            const auto size = pop(Tag::Span);
            check(!depth && checked_null && !inconsistent && created == (id != 0) &&
                  (!id || locals[1].bits == size));
            if (visited) return {};
            if (id) return lists->array_span(id, 0, static_cast<int32_t>(size), false);
            SpanView empty;
            empty.get = [](uint32_t) -> int32_t { throw StorageError{6, "System.IndexOutOfRangeException"}; };
            empty.set = [](uint32_t, int32_t) { throw StorageError{6, "System.IndexOutOfRangeException"}; };
            return empty;
        }
        default: throw ir::Error{5, target().token, il, "unsupported AsSpan instruction", body_.origin};
        }
    }
    throw ir::Error{3, target().token, il, "missing AsSpan return", body_.origin};
}

SpanView LinkedListSpan::execute(IntLists& lists, uint32_t id, uint64_t& fuel) const {
    if (id) lists.items(id);
    return run(&lists, id, fuel, nullptr, false);
}

}  // namespace novaclr::vm::typed
