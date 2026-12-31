#ifndef NOVACLR_BCL_NET10_BYTE_CLEAR_H
#define NOVACLR_BCL_NET10_BYTE_CLEAR_H

#include "intrinsic_call.h"
#include "service_catalog.h"
#include "types/assignability.h"
#include "types/layout_table.h"

#include <cstring>
#include <set>

namespace novaclr::bcl::net10 {
namespace byte_clear {

using Id = std::uint32_t;
using il::Code;
using types::BindingScope;
using types::Definition;

// The consumer remains ordinary managed code. Only authenticated methods
// with this exact byte-borrow and byte-count contract may enter the proof.
inline bool contract(const BindingScope& scope, Definition def) {
    if (def.image != scope.core_library() || !scope.is_framework(def.image)) return false;
    const auto method = scope.image(def.image).method(def.token);
    constexpr std::uint8_t signature[] = {0, 2, 1, 0x10, 5, 0x19};
    return (method.flags & 0x10) && method.rva && !(method.impl_flags & 0x1007) &&
           method.signature.size == sizeof(signature) &&
           !std::memcmp(method.signature.data, signature, sizeof(signature));
}

// Block stores require a fresh initobj of the same local and exact value
// type. Primitive stores need a literal zero of the corresponding width.
// No branch may enter a partially formed store, including the value.
enum class Kind { Address, Number, Zero, Zero64, Block, Read };
struct Value {
    Kind kind;
    Id token = 0;
    bool scalar() const { return kind == Kind::Number || kind == Kind::Zero; }
};

inline bool zero(Value value, const metadata::TypeSignature& type) {
    if (type.element == 0x11) return value.kind == Kind::Block && type.token == value.token;
    if (type.element == 0x0a) return value.kind == Kind::Zero64;
    return (type.element == 6 || type.element == 8) && value.kind == Kind::Zero;
}

// The wrapper itself has an independent pin proof, including exactly one
// call to the registered QCall and a post-call end for every pin.
inline bool clear_import(const BindingScope& scope, Definition wrapper) {
    if (!contract(scope, wrapper)) return false;
    const auto& image = scope.image(wrapper.image);
    const auto body = image.body(wrapper.token);
    if (!body.local_signature || body.has_eh) return false;
    bool matched = false;
    for (const auto& ins : il::decode(body.il)) {
        if (ins.code != Code::Call) continue;
        if (matched || !ins.prefixes.empty() || (ins.operand >> 24) != 6 ||
            classify_service_at(scope, wrapper, {wrapper.image, ins.operand}) != Service::ClearBytes) {
            return false;
        }
        matched = true;
    }
    return matched;
}

struct Access {
    Id offset = unknown_offset;
    Service operation = Service::Managed;
    bool found = false;
};

inline bool call(const BindingScope& scope, Id image, const il::Decoded& ins,
                 std::vector<Value>& stack, Access& requested, bool& store) {
    const auto token = ins.operand;
    if ((token >> 24) == 6) {
        if (stack.size() != 2 || stack.front().kind != Kind::Address || !stack.back().scalar() ||
            !clear_import(scope, {image, token})) return false;
        stack.clear();
        store = true;
        return true;
    }
    if ((token >> 24) != 0x2b) return false;
    const auto& tables = scope.image(image).tables();
    const auto args = metadata::parse_signature(tables.blob(tables.column(token, 1)),
                                                metadata::SignatureKind::MethodSpec);
    if (args.type_arguments.size() != 1) return false;
    const auto& arg = args.type_arguments.front();
    if (arg.pinned || !arg.modifiers.empty() || !arg.children.empty()) return false;
    const auto raw = tables.column(token, 0);
    if (raw & 1u) return false;
    const Definition callee{image, 0x06000000u | (raw >> 1)};
    const auto method = scope.image(image).method(callee.token);
    if (method.owner != scope.find_type(image, "System.Runtime.CompilerServices", "Unsafe").token) return false;
    const bool read = method.name == "ReadUnaligned";
    if (read || method.name == "WriteUnaligned") {
        const auto op = read ? Service::ReadUnaligned : Service::WriteUnaligned;
        if (stack.size() != (read ? 1u : 2u) || stack.front().kind != Kind::Address ||
            classify_service(scope, callee, {op}) != op) return false;
        if (read ? arg.element != 5 : !zero(stack.back(), arg)) return false;
        if (ins.il_offset == requested.offset) requested.found = requested.operation == op;
        stack.clear();
        if (read) stack.push_back({Kind::Read});
        else store = true;
        return true;
    }
    if (arg.element != 5 || stack.size() < 2 || !stack.back().scalar()) return false;
    stack.pop_back();
    if (stack.back().kind != Kind::Address) return false;
    if (method.name == "OpportunisticMisalignment") {
        // Normal IL. Its separate AsPointer proof limits the result to
        // low alignment bits of the borrowed location.
        constexpr std::uint8_t sig[] = {0x10, 1, 2, 0x19, 0x10, 0x1e, 0, 0x19};
        if (method.signature.size != sizeof(sig) || !method.rva ||
            std::memcmp(method.signature.data, sig, sizeof(sig))) return false;
        stack.back() = {Kind::Number};
        return true;
    }
    const auto op = classify_service(scope, callee);
    return op == Service::AddInt32 || op == Service::AddNativeUInt;
}

// Every explicit edge starts with an empty stack. Locals may carry a
// bounded byte address or a number, never a value read from the borrow.
// All stores are additionally checked against the live slice by the VM.
inline bool verify(const BindingScope& scope, Definition consumer, Access request = {}) {
    if (!contract(scope, consumer)) return false;
    const auto& image = scope.image(consumer.image);
    const auto body = image.body(consumer.token);
    if (body.has_eh || !body.local_signature) return false;
    const auto& tables = image.tables();
    const auto locals = metadata::parse_signature(tables.blob(tables.column(body.local_signature, 0)),
                                                  metadata::SignatureKind::Local);
    for (const auto& type : locals.parameters) {
        if (type.pinned || !type.modifiers.empty()) return false;
        if (type.element == 0x10 && type.children.size() == 1 && type.children[0].element == 5) continue;
        if (type.element != 0x19 && type.element != 0x11) return false;
    }
    const auto code = il::decode(body.il);
    std::set<Id> joins;
    for (const auto& ins : code) {
        if (!ins.prefixes.empty()) return false;
        if (ins.code >= Code::Br && ins.code <= Code::BltUn) joins.insert(ins.operand);
    }
    std::vector<Value> stack;
    bool store = false, returns = false;
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto& ins = code[i];
        const auto n = ins.operand;
        if (!stack.empty() && joins.count(ins.il_offset)) return false;
        switch (ins.code) {
        case Code::Ldarg:
            if (n > 1) return false;
            stack.push_back({n ? Kind::Number : Kind::Address});
            break;
        case Code::Starg:
            if (n > 1 || stack.size() != 1 ||
                stack.back().kind != (n ? Kind::Number : Kind::Address)) return false;
            stack.clear();
            break;
        case Code::Ldloc:
        case Code::Stloc: {
            if (n >= locals.parameters.size()) return false;
            const auto type = locals.parameters[n].element;
            if (type != 0x10 && type != 0x19) return false;
            const auto kind = type == 0x10 ? Kind::Address : Kind::Number;
            if (ins.code == Code::Ldloc) stack.push_back({kind});
            else {
                if (stack.size() != 1 || stack.back().kind != kind) return false;
                stack.clear();
            }
            break;
        }
        case Code::Ldloca: {
            if (n >= locals.parameters.size() || i + 2 >= code.size()) return false;
            const auto& local = locals.parameters[n];
            const auto& init = code[++i];
            const auto& load = code[++i];
            if (local.element != 0x11 || init.code != Code::Initobj || init.operand != local.token ||
                load.code != Code::Ldloc || load.operand != n || joins.count(init.il_offset) ||
                joins.count(load.il_offset)) return false;
            stack.push_back({Kind::Block, local.token});
            break;
        }
        case Code::LdcI4:
            stack.push_back({n ? Kind::Number : Kind::Zero});
            break;
        case Code::ConvI:
            if (stack.empty() || !stack.back().scalar()) return false;
            stack.back() = {Kind::Number};
            break;
        case Code::ConvI8:
            if (stack.empty() || stack.back().kind != Kind::Zero) return false;
            stack.back() = {Kind::Zero64};
            break;
        case Code::Sub:
        case Code::And:
        case Code::RemUn:
        case Code::ShrUn:
            if (stack.size() != 2 || !stack.front().scalar() || !stack.back().scalar()) return false;
            stack.pop_back();
            stack.front() = {Kind::Number};
            break;
        case Code::Call:
            if (!call(scope, consumer.image, ins, stack, request, store)) return false;
            break;
        case Code::Pop:
            if (stack.size() != 1 || stack.front().kind != Kind::Read) return false;
            stack.clear();
            break;
        case Code::StindI1:
            if (stack.size() != 2 || stack.front().kind != Kind::Address ||
                stack.back().kind != Kind::Zero) return false;
            store = true;
            stack.clear();
            break;
        case Code::Brfalse:
        case Code::Brtrue:
            if (stack.size() != 1 || !stack.front().scalar()) return false;
            stack.clear();
            break;
        case Code::BleUn:
        case Code::BgtUn:
        case Code::BltUn:
            if (stack.size() != 2 || !stack.front().scalar() || !stack.back().scalar()) return false;
            stack.clear();
            break;
        case Code::Ret:
            if (!stack.empty()) return false;
            returns = true;
            break;
        default:
            return false;
        }
        if (stack.size() > body.max_stack) return false;
    }
    return store && returns && stack.empty() && (request.offset == unknown_offset || request.found);
}

inline Service operation(const types::InstantiationTable& table, types::MethodId caller,
                         const ir::ManagedBinding& b, Id offset, Id* remaining = nullptr) {
    const auto def = table.method(caller).definition;
    if (!intrinsic_call::static_call(b) || b.parameters.empty() || b.parameters.size() > 2 ||
        !contract(table.scope(), def)) return Service::Managed;
    const auto& target = table.method(b.symbol);
    const auto byte = b.parameters.front().type;
    if (!byte || table.type(byte).element != 5 || !(b.parameters.front() == ir::ValueType{ir::Kind::ByRef, byte}) ||
        target.arguments.size() != 1 || target.parameters.size() != b.parameters.size()) return Service::Managed;
    const auto element = target.arguments.front();
    const bool read = b.parameters.size() == 1;
    if (read) {
        if (element != byte || !(b.value == ir::ValueType{ir::Kind::I32, element})) return Service::Managed;
    } else {
        const auto code = table.type(element).element;
        const auto kind = !code ? ir::Kind::Value : code == 0x0a ? ir::Kind::I64 : ir::Kind::I32;
        if (!(b.value == ir::ValueType{}) ||
            !(b.parameters.back() == ir::ValueType{kind, element})) return Service::Managed;
    }
    const auto op = read ? Service::ReadUnaligned : Service::WriteUnaligned;
    if (remaining) {
        const auto bytes = table.scope().image(def.image).body(def.token).il.size;
        intrinsic_call::reserve_scans(def, offset, bytes, *remaining);
    }
    if (intrinsic_call::call_operand(table, caller, offset, b.symbol) &&
        verify(table.scope(), def, {offset, op})) return op;
    return Service::Managed;
}

}  // namespace byte_clear

inline bool valid_byte_clear_site(const types::InstantiationTable& table, types::MethodId caller,
                                  const ir::ManagedSite& site) {
    const auto op = static_cast<Service>(site.binding.service);
    const bool read = op == Service::ReadUnaligned;
    if ((!read && op != Service::WriteUnaligned) || site.op != ir::ManagedOp::Call ||
        site.count != (read ? 1u : 2u) || site.binding.parameters.size() != site.count ||
        site.input_facts.size() != site.count || !(site.result == site.binding.value) ||
        site.destination != (read ? site.source : 0)) return false;
    bool found = false;
    for (const auto& root : site.roots) {
        if (root.slot != site.source) continue;
        if (found || !(root.value == site.binding.parameters.front())) return false;
        found = true;
    }
    return found && byte_clear::operation(table, caller, site.binding, site.il_offset) == op;
}

}  // namespace novaclr::bcl::net10

#endif

