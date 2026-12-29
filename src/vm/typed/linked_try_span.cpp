#include "vm/typed/linked_try_span.h"

#include "metadata/method_identity.h"
#include "vm/typed/local_method_spec.h"

#include <algorithm>
#include <array>
#include <map>
#include <string>
#include <string_view>

namespace novaclr::vm::typed {
namespace {

using metadata::TypeNode;
using E = metadata::ElementType;
constexpr uint32_t rid_mask = 0x00ffffffu;
constexpr metadata::GenericScope helper_scope{0, 1};
constexpr size_t instruction_limit = 256;
constexpr size_t stack_limit = 16;
constexpr std::string_view framework_suffix =
    ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

bool framework(std::string_view identity, std::string_view assembly) {
    return identity.substr(0, assembly.size()) == assembly && identity.substr(assembly.size()) == framework_suffix;
}

void require(bool ok, size_t offset, const char* reason) {
    if (!ok) throw metadata::ParseError{5, offset, reason};
}

bool variable(const TypeNode& node, E kind = E::MethodVar) {
    return node.kind == kind && !node.variable;
}

bool array_of(const TypeNode& node, E kind) {
    return node.kind == E::SzArray && node.children.size() == 1 && variable(node.children.front(), kind);
}

constexpr std::string_view enumerable = "System.Collections.Generic.IEnumerable`1";
constexpr std::string_view list = "System.Collections.Generic.List`1";
constexpr std::string_view marshal = "System.Runtime.InteropServices.CollectionsMarshal";
constexpr std::string_view span = "System.Span`1";
constexpr std::string_view read_only = "System.ReadOnlySpan`1";

// The caller selected the two immutable implementation modules. Only these
// framework facade -> CoreLib contracts are usable by this service binder.
class Contracts {
public:
    explicit Contracts(const Module& linq, const Module& core)
        : source(linq.pe, linq.tables), target(core.pe, core.tables), linq_(linq), core_(core) {
        const auto& t = core.tables;
        for (const auto& pair : core.classes) {
            const auto token = pair.first;
            const auto row = token & rid_mask;
            const auto& type = pair.second;
            if (type.enclosing || (type.attributes & 7u) != 1u) continue;
            const auto name = t.string(t.get(2, row, 1));
            const auto ns = t.string(t.get(2, row, 2));
            if (name.find_first_of(".+") != name.npos || ns.find('+') != ns.npos) continue;
            const auto full = std::string(ns) + "." + std::string(name);
            if (full != list && full != marshal && full != span && full != read_only && full != enumerable &&
                full != "System.Object" && full != "System.Type" && full != "System.RuntimeTypeHandle" &&
                full != "System.Runtime.CompilerServices.Unsafe") continue;
            require(definitions_.emplace(full, token).second, t.offset(2, row, 1), "ambiguous span service type");
        }
    }

    uint32_t definition(std::string_view name) const {
        const auto it = definitions_.find(name);
        require(it != definitions_.end(), 0, "missing span service type");
        return it->second;
    }

    metadata::ResolvedType resolve(bool core, uint32_t ref, std::string_view name) const {
        if (core) {
            require(!ref, 0, "unexpected external span service definition");
        } else {
            const auto assembly = name == list ? "System.Collections" :
                name == marshal ? "System.Runtime.InteropServices" : "System.Runtime";
            require(ref && framework(metadata::read_assembly_ref(linq_.pe, linq_.tables, ref), assembly),
                    0, "wrong span service facade");
        }
        return {1, definition(name) & rid_mask};
    }

    uint32_t imported(uint32_t token) const {
        require(token >> 24 == 1, 0, "expected framework TypeRef");
        const auto path = metadata::read_reference_path(linq_.tables, token);
        return 0x02000000u | resolve(false, path.assembly_ref, path.type).type_rid;
    }

    bool constructed(const TypeNode& node, std::string_view name, E parameter = E::MethodVar,
                     bool core = false) const {
        if (node.kind != E::GenericInst || node.children.size() != 2 ||
            !variable(node.children[1], parameter)) return false;
        const auto& head = node.children[0];
        const auto kind = name == list || name == enumerable ? E::Class : E::ValueType;
        return head.kind == kind && (core ? head.type_token : imported(head.type_token)) == definition(name);
    }

    const Method& service(uint32_t token) {
        const metadata::MethodTypeResolver routes{this, 0, 1,
            [](void* context, bool core, uint32_t ref, std::string_view name) {
                return static_cast<const Contracts*>(context)->resolve(core, ref, name);
            }};
        const auto bound = metadata::resolve_method_identity(source, token, target, routes, helper_scope);
        const auto& method = core_.image.methods.at((bound.method_token & rid_mask) - 1);
        require(bound.declaring_type == bound.referenced_type && method.token == bound.method_token &&
                core_.owners.at(method.token) == bound.declaring_type && method.il_size &&
                !(method.impl_flags & ~0x0348u), method.signature_offset, "invalid span service target");
        return method;
    }

    metadata::MethodSignatureReader source;
    metadata::MethodSignatureReader target;

private:
    const Module& linq_;
    const Module& core_;
    std::map<std::string, uint32_t, std::less<>> definitions_;
};

void verify_definition(const Module& linq, const Method& method, const Contracts& types) {
    const auto& t = linq.tables;
    const auto row = method.token & rid_mask;
    const auto owner = linq.owners.at(method.token);
    require(method.name == "TryGetSpan" && method.type == "System.Linq.Enumerable" &&
            t.string(t.get(2, owner & rid_mask, 1)) == "Enumerable" &&
            t.string(t.get(2, owner & rid_mask, 2)) == "System.Linq" &&
            !linq.classes.at(owner).enclosing && method.flags == 0x93 && !method.has_sections &&
            method.local_count == 1 && method.parameter_count == 2 && method.local_signature >> 24 == 17,
            method.signature_offset, "expected static Enumerable.TryGetSpan");
    const auto tree = types.source.read(method.token);
    const auto& slots = tree.signature.children;
    require(tree.generic_arity == 1 && tree.signature.calling_convention == 0x10 && slots.size() == 3 &&
            slots[0].kind == E::Boolean && types.constructed(slots[1], enumerable) &&
            slots[2].kind == E::ByRef && slots[2].children.size() == 1 &&
            types.constructed(slots[2].children[0], read_only),
            method.signature_offset, "invalid TryGetSpan signature");
    const auto first = t.get(6, row, 5);
    const auto end = row == t.count(6) ? t.count(8) + 1 : t.get(6, row + 1, 5);
    require(first && end == first + 2 && t.get(8, first, 1) == 1 && !t.get(8, first, 0) &&
            t.get(8, first + 1, 1) == 2 && t.get(8, first + 1, 0) == 2,
            method.signature_offset, "expected TryGetSpan out parameter");
    const auto blob = t.blob(t.get(17, method.local_signature & rid_mask, 0));
    const auto locals = metadata::decode_local_signature_tree(linq.image.bytes.data() + blob.offset,
        blob.size, blob.offset, {t.count(2), t.count(1), 0, 1});
    require(locals.size() == 1 && locals[0].kind == E::Boolean, blob.offset, "invalid TryGetSpan locals");
}

}  // namespace

namespace {
enum class Tag : uint8_t { Boolean, Object, Type, Handle, Array, List, Span, ReadOnlySpan, Out };
struct Slot {
    Tag tag;
    uint8_t value;
};
struct EntryState {
    bool visited = false;
    size_t depth = 0;
    std::array<Tag, stack_limit> tags{};
};
}  // namespace

struct LinkedTrySpan::Verification {
    std::vector<EntryState> entries;
};

LinkedTrySpan::LinkedTrySpan(const Module& linq, const Module& core, const Method& caller,
                             uint32_t operand, const LinkedArguments& scope) {
    require(framework(metadata::token_identity(linq.pe, linq.tables), "System.Linq") &&
            linked_core_module(core), 0, "invalid TryGetSpan modules");
    const bool from_type = scope.method.empty() && scope.declaring.size() == 1;
    require(!scope.method.empty() || from_type, caller.il_offset, "missing TryGetSpan caller closure");
    const auto element = static_cast<E>(from_type ? scope.declaring.front() : scope.method.front());
    const auto closed = local_integer_spec(linq, caller, operand, element, scope);
    require(closed.arguments.method.size() == 1, caller.il_offset, "invalid TryGetSpan closure");
    initialize(linq, core, caller, operand, *closed.method, static_cast<uint8_t>(element));
}

LinkedTrySpan::LinkedTrySpan(const Module& linq, const Module& core, const Method& caller,
                             uint32_t operand, const std::vector<TypeNode>& arguments) {
    const auto scope = metadata::method_definition_scope(linq.tables, caller.token);
    require(framework(metadata::token_identity(linq.pe, linq.tables), "System.Linq") &&
            linked_core_module(core) && !scope.type_arity && scope.method_arity == arguments.size() &&
            !arguments.empty() && arguments.size() <= 3 && arguments.front().kind == E::I4 &&
            &linq.image.methods.at((caller.token & rid_mask) - 1) == &caller &&
            operand >> 24 == 43 && !(linq.tables.get(43, operand & rid_mask, 0) & 1u),
            caller.il_offset, "invalid TryGetSpan generic caller");
    const auto closed = metadata::close_method_spec(linq.pe, linq.tables, operand, {}, arguments);
    const auto& method = linq.image.methods.at((closed.method_token & rid_mask) - 1);
    require(closed.declaring_arguments.empty() && closed.arguments.size() == 1 &&
            closed.arguments.front().kind == E::I4 && !closed.arguments.front().type_token &&
            closed.arguments.front().children.empty() && method.token == closed.method_token &&
            linq.owners.at(caller.token) == closed.declaring_type &&
            linq.owners.at(method.token) == closed.declaring_type &&
            linked_static_body(method) && linked_module_access(method, true),
            caller.il_offset, "invalid generic TryGetSpan call");
    initialize(linq, core, caller, operand, method, static_cast<uint8_t>(E::I4));
}

void LinkedTrySpan::initialize(const Module& linq, const Module& core, const Method& caller,
                               uint32_t operand, const Method& definition, uint8_t element_tag) {
    const auto element = static_cast<E>(element_tag);
    Function parent;
    parent.method = &caller;
    decode(linq, parent);
    require(std::any_of(parent.code.begin(), parent.code.end(), [operand](const Instruction& ins) {
        return ins.op == 0x28 && ins.operand == operand && !ins.constraint && !ins.tail;
    }), caller.il_offset, "missing direct TryGetSpan call");

    Contracts types(linq, core);
    body_.method = &definition;
    body_.origin = &linq.image;
    verify_definition(linq, target(), types);
    decode(linq, body_);
    if (body_.code.size() > instruction_limit || target().max_stack > stack_limit) {
        fail(target().token, 0, 7, "TryGetSpan frame limit");
    }
    using Op = Edge::Op;
    const auto& t = linq.tables;
    const auto shape = [&](const TypeNode& argument) {
        if (array_of(argument, E::MethodVar)) return Op::ArrayHandle;
        if (types.constructed(argument, list)) return Op::ListHandle;
        throw metadata::ParseError{5, argument.file_offset, "unsupported TryGetSpan type argument"};
    };
    const auto bind = [&](const Instruction& ins) -> Edge {
        const auto token = ins.operand;
        const auto at = target().il_offset + ins.il;
        const auto& method = types.service(token);
        const auto signature = types.target.read(method.token);
        const auto& slots = signature.signature.children;
        const auto convention = signature.signature.calling_convention;
        const auto& owner = method.type;
        const auto& name = method.name;
        const auto type = [&](const TypeNode& node) {
            return node.kind == E::Class && node.type_token == types.definition("System.Type");
        };
        const auto constraints = [&](const std::vector<TypeNode>& declaring, const std::vector<TypeNode>& args) {
            metadata::validate_generic_method_constraints(core.pe, core.tables, method.token, declaring, args);
        };
        TypeNode integer;
        integer.kind = element;
        if (token >> 24 == 43 && ins.op == 0x28 && method.flags == 0x96 &&
            convention == 0x10 && signature.generic_arity == 1 && slots.size() == 2) {
            const auto spec = metadata::read_method_spec(linq.pe, t, token, helper_scope);
            require(spec.arguments.size() == 1, at, "invalid span service arity");
            const auto& arg = spec.arguments[0];
            if (owner == "System.Runtime.CompilerServices.Unsafe" && name == "As" &&
                variable(slots[0]) && slots[1].kind == E::Object) {
                const bool array = shape(arg) == Op::ArrayHandle;
                auto bound = arg;
                if (!array) bound.children.front().type_token = types.definition(list);
                bound.children.back() = integer;
                constraints({}, {bound});
                return {array ? Op::CastArray : Op::CastList, &method};
            }
            if (owner == marshal && name == "AsSpan" && variable(arg) &&
                types.constructed(slots[0], span, E::MethodVar, true) &&
                types.constructed(slots[1], list, E::MethodVar, true)) {
                constraints({}, {integer});
                return {Op::BorrowList, &method};
            }
        }
        require(token >> 24 == 10 && !signature.generic_arity, at, "expected span service MemberRef");
        const auto parent_type = t.get(10, token & rid_mask, 0);
        if ((parent_type & 7u) == 1u) {
            if (ins.op == 0x6f && owner == "System.Object" && name == "GetType" && method.flags == 0x86 &&
                convention == 0x20 && slots.size() == 1 && type(slots[0])) return {Op::GetType, &method};
            if (ins.op == 0x28 && owner == "System.Type" && !convention) {
                if (name == "GetTypeFromHandle" && method.flags == 0x96 && slots.size() == 2 &&
                    type(slots[0]) && slots[1].kind == E::ValueType &&
                    slots[1].type_token == types.definition("System.RuntimeTypeHandle")) {
                    return {Op::FromHandle, &method};
                }
                if (name == "op_Equality" && method.flags == 0x896 && slots.size() == 3 &&
                    slots[0].kind == E::Boolean && type(slots[1]) && type(slots[2])) return {Op::Equal, &method};
            }
        } else if ((parent_type & 7u) == 4u && ins.op == 0x28 && name == "op_Implicit" &&
                   method.flags == 0x896 && !convention && slots.size() == 2 &&
                   types.constructed(slots[0], read_only, E::Var, true)) {
            const auto spec = metadata::read_type_spec(linq.pe, t, 0x1b000000u | (parent_type >> 3), helper_scope);
            require(types.constructed(spec.type, owner), at, "wrong span conversion owner");
            constraints({integer}, {});
            if (owner == read_only && array_of(slots[1], E::Var)) return {Op::BorrowArray, &method};
            if (owner == span && types.constructed(slots[1], span, E::Var, true)) return {Op::ReadOnly, &method};
        }
        throw metadata::ParseError{5, at, "unsupported TryGetSpan service"};
    };

    for (const auto& ins : body_.code) {
        if (ins.constraint || ins.tail || ins.is_volatile || ins.read_only || ins.alignment) {
            fail(target().token, ins.il, 5, "unsupported TryGetSpan prefix");
        }
        Edge edge;
        if (ins.op == 0x28 || ins.op == 0x6f) {
            edge = bind(ins);
        } else if (ins.op == 0xd0 || ins.op == 0x81 || ins.op == 0xfe15) {
            const auto spec = metadata::read_type_spec(linq.pe, t, ins.operand, helper_scope);
            if (ins.op == 0xd0) edge.op = shape(spec.type);
            else if (!types.constructed(spec.type, read_only)) {
                fail(target().token, ins.il, 5, "wrong TryGetSpan output type");
            }
        }
        edges_.push_back(edge);
    }

    // Exhaustive verification over the only input to control flow. Services
    // cannot provide data to this IL except for the three exact type tags.
    // No borrow, audit, managed allocation or user callback during binding.
    Verification verification;
    verification.entries.resize(body_.code.size());
    for (auto source : {SpanSource::Array, SpanSource::List, SpanSource::Other}) {
        uint32_t limit = static_cast<uint32_t>(body_.code.size());
        execute(source, limit, {}, {}, &verification);
    }
    for (size_t i = 0; i < verification.entries.size(); ++i) {
        if (!verification.entries[i].visited) fail(target().token, body_.code[i].il, 5, "unverified TryGetSpan path");
    }
}

template<class Fuel>
bool LinkedTrySpan::execute(SpanSource source, Fuel& budget, const Borrow& borrow, const Audit& audit,
                            Verification* verification) const {
    using Op = Edge::Op;
    const auto owner = static_cast<uint8_t>(source);
    constexpr auto array = static_cast<uint8_t>(SpanSource::Array);
    constexpr auto list_owner = static_cast<uint8_t>(SpanSource::List);
    if ((source != SpanSource::Array && source != SpanSource::List && source != SpanSource::Other) ||
        (!verification && !borrow)) throw ir::Error{3, target().token, 0, "invalid TryGetSpan input", body_.origin};

    std::array<Slot, stack_limit> stack{};
    size_t depth = 0;
    bool initialized = target().init_locals;
    uint8_t local = 0;
    bool written = false;
    constexpr uint8_t empty = 0xff;
    uint8_t output = empty;
    uint32_t pc = 0;
    uint32_t il = 0;
    const auto check = [&](bool ok, const char* reason) {
        if (!ok) throw ir::Error{3, target().token, il, reason, body_.origin};
    };
    const auto push = [&](Tag tag, uint8_t value = 0) {
        check(depth < target().max_stack && depth < stack.size(), "TryGetSpan stack overflow");
        stack[depth++] = {tag, value};
    };
    const auto pop = [&](Tag tag) {
        check(depth && stack[depth - 1].tag == tag, "TryGetSpan stack type");
        return stack[--depth].value;
    };
    while (pc < body_.code.size()) {
        const auto& ins = body_.code[pc];
        const auto& edge = edges_[pc];
        il = ins.il;
        if (!budget) throw ir::Error{7, target().token, il, "TryGetSpan instruction budget", body_.origin};
        --budget;
        if (verification) {
            auto& entry = verification->entries[pc];
            if (entry.visited) {
                check(depth == entry.depth, "inconsistent TryGetSpan merge depth");
                for (size_t i = 0; i < depth; ++i) {
                    check(entry.tags[i] == stack[i].tag, "inconsistent TryGetSpan merge type");
                }
            } else {
                entry.visited = true;
                entry.depth = depth;
                for (size_t i = 0; i < depth; ++i) entry.tags[i] = stack[i].tag;
            }
        }
        ++pc;
        switch (ins.op) {
        case 0x00: break;
        case 0x02: push(Tag::Object, owner); break;
        case 0x03: push(Tag::Out); break;
        case 0x06:
            check(initialized, "uninitialized TryGetSpan local");
            push(Tag::Boolean, local);
            break;
        case 0x0a: local = pop(Tag::Boolean); initialized = true; break;
        case 0x16: case 0x17: push(Tag::Boolean, static_cast<uint8_t>(ins.operand)); break;
        case 0x2b: case 0x38: pc = ins.target; break;
        case 0x2c: case 0x39:
            if (!pop(Tag::Boolean)) pc = ins.target;
            break;
        case 0xd0: push(Tag::Handle, edge.op == Op::ArrayHandle ? array : list_owner); break;
        case 0x28: case 0x6f:
            if (audit) audit(ins, *edge.service);
            switch (edge.op) {
            case Op::GetType: push(Tag::Type, pop(Tag::Object)); break;
            case Op::FromHandle: push(Tag::Type, pop(Tag::Handle)); break;
            case Op::Equal: {
                const auto right = pop(Tag::Type);
                push(Tag::Boolean, pop(Tag::Type) == right);
                break;
            }
            case Op::CastArray: case Op::CastList: {
                const auto object = pop(Tag::Object);
                const auto to_array = edge.op == Op::CastArray;
                check(object == (to_array ? array : list_owner), "unsafe TryGetSpan reinterpretation");
                push(to_array ? Tag::Array : Tag::List, object);
                break;
            }
            case Op::BorrowArray: case Op::BorrowList: {
                const auto from_array = edge.op == Op::BorrowArray;
                const auto object = pop(from_array ? Tag::Array : Tag::List);
                check(object == owner, "invalid TryGetSpan borrow");
                if (!verification) borrow(source);
                push(from_array ? Tag::ReadOnlySpan : Tag::Span, object);
                break;
            }
            case Op::ReadOnly: push(Tag::ReadOnlySpan, pop(Tag::Span)); break;
            default: throw ir::Error{5, target().token, il, "unbound TryGetSpan call", body_.origin};
            }
            break;
        case 0x81: case 0xfe15:
            check(!written, "duplicate TryGetSpan write");
            if (ins.op == 0x81) output = pop(Tag::ReadOnlySpan);
            pop(Tag::Out);
            written = true;
            break;
        case 0x2a: {
            const bool result = pop(Tag::Boolean) != 0;
            check(!depth && written && output == (result ? owner : empty),
                  "inconsistent TryGetSpan return");
            return result;
        }
        default: throw ir::Error{5, target().token, il, "unsupported TryGetSpan instruction", body_.origin};
        }
    }
    throw ir::Error{3, target().token, il, "missing TryGetSpan return", body_.origin};
}

bool LinkedTrySpan::run(SpanSource source, uint32_t& budget, const Borrow& borrow, const Audit& audit) const {
    return execute(source, budget, borrow, audit, nullptr);
}

bool LinkedTrySpan::run(SpanSource source, uint64_t& budget, const Borrow& borrow, const Audit& audit) const {
    return execute(source, budget, borrow, audit, nullptr);
}

}  // namespace novaclr::vm::typed
