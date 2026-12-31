#include "array_view.h"

#include "service_catalog.h"
#include "il/decode.h"

#include <algorithm>
#include <initializer_list>
#include <set>

namespace novaclr::bcl::net10 {
namespace {

using Id = std::uint32_t;
using il::Code;
using ir::Kind;
using ir::ManagedOp;
using ir::ValueType;
using types::Definition;

enum class Caller {
    Other, Copy, CopyImpl, Rank, ElementSize, BufferBlockCopy, BufferGetByte, BufferSetByte,
    UnsafeArrayAsSpan
};

bool signature(Bytes bytes, std::initializer_list<std::uint8_t> expected) {
    return bytes.size == expected.size() && std::equal(expected.begin(), expected.end(), bytes.data);
}

// A private projection depends on the exact owner and declaration in the
// digest-pinned CoreLib, not on a method name, token or user input alone.
Caller identify(const types::BindingScope& scope, Definition definition) {
    if (scope.core_library() != definition.image || !scope.is_framework(definition.image)) {
        return Caller::Other;
    }
    const auto& image = scope.image(definition.image);
    const auto method = image.method(definition.token);
    const Definition owner{definition.image, method.owner};
    if (owner == scope.find_type(definition.image, "System.Runtime.CompilerServices", "RuntimeHelpers")) {
        if (method.name == "GetMultiDimensionalArrayRank" && method.flags == 0x93 && method.impl_flags == 0x100 &&
            signature(method.signature, {0x00, 0x01, 0x08, 0x12, 0x81, 0xd0})) {
            return Caller::Rank;
        }
        if (method.name == "GetElementSize" && method.flags == 0x93 && !method.impl_flags &&
            signature(method.signature, {0x00, 0x01, 0x07, 0x12, 0x81, 0xd0})) {
            return Caller::ElementSize;
        }
        return Caller::Other;
    }
    if (!method.impl_flags && method.flags == 0x96 && owner == scope.find_type(definition.image, "System", "Buffer")) {
        if (method.name == "BlockCopy" &&
            signature(method.signature, {0x00, 0x05, 0x01, 0x12, 0x81, 0xd0, 0x08, 0x12, 0x81, 0xd0, 0x08, 0x08})) {
            return Caller::BufferBlockCopy;
        }
        if (method.name == "GetByte" &&
            signature(method.signature, {0x00, 0x02, 0x05, 0x12, 0x81, 0xd0, 0x08})) {
            return Caller::BufferGetByte;
        }
        if (method.name == "SetByte" &&
            signature(method.signature, {0x00, 0x03, 0x01, 0x12, 0x81, 0xd0, 0x08, 0x05})) {
            return Caller::BufferSetByte;
        }
        return Caller::Other;
    }
    if (method.impl_flags || owner != scope.find_type(definition.image, "System", "Array")) {
        return Caller::Other;
    }
    if (method.name == "CopyImpl" && method.flags == 0x91 &&
        signature(method.signature, {0, 6, 1, 0x12, 0x81, 0xd0, 8, 0x12, 0x81, 0xd0, 8, 8, 2})) {
        return Caller::CopyImpl;
    }
    if (method.name == "Copy" && method.flags == 0x96 &&
        (signature(method.signature, {0x00, 0x03, 0x01, 0x12, 0x81, 0xd0, 0x12, 0x81, 0xd0, 0x08}) ||
         signature(method.signature, {0x00, 0x05, 0x01, 0x12, 0x81, 0xd0, 0x08, 0x12, 0x81, 0xd0, 0x08, 0x08}))) {
        return Caller::Copy;
    }
    if (method.name == "UnsafeArrayAsSpan" && method.flags == 0x91 &&
        signature(method.signature,
                  {0x10, 0x01, 0x03, 0x15, 0x11, 0x87, 0x1c, 0x01, 0x1e, 0x00, 0x12, 0x81, 0xd0, 0x08, 0x08})) {
        return Caller::UnsafeArrayAsSpan;
    }
    return Caller::Other;
}

void require(bool test, Id offset = unknown_offset) {
    if (!test) {
        throw Failure{Error::Unsupported, "Unproven private array view", unknown_offset, offset};
    }
}

// The private RawArrayData reference is a temporary view of the incoming
// SZ array. It never acquires an independently usable object identity.
// Follow its entire use chain, including the signed checked conversion.
// The accessor name, row number and byte offsets are not evidence.
struct LengthRead {
    Id projection_offset = 0;
    Id projection_token = 0;
    Id projection = 0;
    Id field_offset = 0;
    Id field_token = 0;
    Id field = 0;
    Kind result = Kind::Void;
};

std::optional<LengthRead> length_read(types::InstantiationTable& table, types::MethodId caller) {
    const auto& method = table.method(caller);
    const auto& scope = table.scope();
    const auto source = method.definition;
    if (scope.core_library() != source.image || !scope.is_framework(source.image) ||
        !method.arguments.empty() || !method.parameters.empty() || (method.flags & 0x10) ||
        method.owner != table.core_type("Array")) {
        return {};
    }
    const auto& image = scope.image(source.image);
    const auto info = image.method(source.token);
    const bool native = signature(info.signature, {0x20, 0, 0x19});
    if (!info.rva || info.impl_flags || (!native && !signature(info.signature, {0x20, 0, 8}))) {
        return {};
    }
    const auto body = image.body(source.token);
    if (body.has_eh) {
        return {};
    }
    // All nontrivial instructions must belong to one straight-line chain.
    // No join, second consumer, saved address or alternate exit is allowed.
    enum class Value { Empty, Receiver, View, Unsigned, Converted, Returned };
    auto value = Value::Empty;
    LengthRead read;
    for (const auto& ins : il::decode(body.il)) {
        if (!ins.prefixes.empty()) return {};
        switch (ins.code) {
        case Code::Nop:
            break;
        case Code::Ldarg:
            if (value != Value::Empty || ins.operand) return {};
            value = Value::Receiver;
            break;
        case Code::Call:
            if (value != Value::Receiver) return {};
            read.projection_offset = ins.il_offset;
            read.projection_token = ins.operand;
            value = Value::View;
            break;
        case Code::Ldfld:
            if (value != Value::View) return {};
            read.field_offset = ins.il_offset;
            read.field_token = ins.operand;
            value = Value::Unsigned;
            break;
        case Code::ConvU: case Code::ConvOvfI4Un:
            if (value != Value::Unsigned || native != (ins.code == Code::ConvU)) return {};
            read.result = native ? Kind::NativeInt : Kind::I32;
            value = Value::Converted;
            break;
        case Code::Ret:
            if (value != Value::Converted) return {};
            value = Value::Returned;
            break;
        default:
            return {};
        }
    }
    if (value != Value::Returned) return {};
    read.projection = table.bind_method(caller, read.projection_token);
    const auto& cast = table.method(read.projection);
    if (!matches_array_projection(scope, cast.definition, Service::ArrayRawView) ||
        cast.arguments.size() != 1 || cast.result != cast.arguments.front() ||
        table.type(cast.result).definition !=
            scope.find_type(source.image, "System.Runtime.CompilerServices", "RawArrayData")) {
        return {};
    }
    read.field = table.bind_field(caller, read.field_token);
    const auto& field = table.field(read.field);
    if (field.owner != cast.result || field.value != table.primitive(9) ||
        !matches_array_projection(scope, field.definition, Service::ArrayLength)) {
        return {};
    }
    return read;
}

// The private value occupies one evaluation slot between projection and
// field read. Recheck the physical use and roots before rewriting the field.
// No instruction can copy the view, branch into it or leave it live.
void check_length_use(const ir::CheckedMethod& method, ValueType array, Kind result,
                      Id projection, Id field) {
    require(method.argument_count == 1 && method.regions.empty());
    Id next = 0;
    Id slot = unknown_offset;
    bool source = false, projected = false, read = false, converted = false, returned = false;
    const auto rooted = [&](const ir::ManagedSite& site) {
        return std::any_of(site.roots.begin(), site.roots.end(), [&](const ir::Root& root) {
            return root.slot == slot && root.value == array;
        });
    };
    for (const auto& ins : method.instructions) {
        if (ins.op == ir::Op::Nop) continue;
        require(!returned, ins.il_offset);
        if (ins.op != ir::Op::Managed) {
            require(read && ins.x == slot, ins.il_offset);
            if (result == Kind::I32) {
                require(converted && ins.op == ir::Op::Ret, ins.il_offset);
                returned = true;
            } else {
                require(!converted && ins.op == ir::Op::ConvU && ins.y == slot, ins.il_offset);
                converted = true;
            }
            continue;
        }
        require(ins.y == next && next < method.sites.size(), ins.il_offset);
        const auto& site = method.sites[next++];
        require(ins.il_offset == site.il_offset && ins.x == site.source &&
                ins.z == site.count && site.count == 1, ins.il_offset);
        if (!source) {
            require(site.op == ManagedOp::Copy && !site.binding.service && !site.source &&
                    site.result == array && site.destination > method.local_count &&
                    site.destination < method.slot_count, ins.il_offset);
            slot = site.destination;
            source = true;
        } else if (!projected) {
            require(ins.il_offset == projection && site.op == ManagedOp::Call &&
                    site.source == slot && site.destination == slot && rooted(site), ins.il_offset);
            projected = true;
        } else if (!read) {
            require(ins.il_offset == field && site.op == ManagedOp::LoadField &&
                    site.source == slot && site.destination == slot && rooted(site), ins.il_offset);
            read = true;
        } else {
            require(!site.binding.service && site.source == slot, ins.il_offset);
            if (result == Kind::I32) {
                require(!converted && site.op == ManagedOp::Numeric && site.destination == slot &&
                        site.binding.numeric == ir::Numeric::ConvOvfI4Un, ins.il_offset);
                converted = true;
            } else {
                require(converted && site.op == ManagedOp::Return, ins.il_offset);
                returned = true;
            }
        }
    }
    require(returned && next == method.sites.size());
}

bool array_rank_query(types::InstantiationTable& table, types::MethodId id) {
    const auto& scope = table.scope();
    const auto source = table.method(id).definition;
    if (identify(scope, source) != Caller::Rank) {
        return false;
    }
    const auto& image = scope.image(source.image);
    const auto body = image.body(source.token);
    const auto code = il::decode(body.il);
    if (body.has_eh || code.size() != 6 || code[0].code != Code::Ldarg || code[0].operand ||
        code[1].code != Code::Call || code[2].code != Code::Call ||
        code[3].code != Code::Ldarg || code[3].operand || code[4].code != Code::Call ||
        code[5].code != Code::Ret) {
        return false;
    }
    for (const auto& ins : code) {
        if (!ins.prefixes.empty()) {
            return false;
        }
    }
    const auto member = [&](Id i) { return table.method(table.bind_method(id, code[i].operand)).definition; };
    const auto gc = member(4);
    if (gc.image != source.image) {
        return false;
    }
    const auto keep = image.method(gc.token);
    return keep.owner == scope.find_type(gc.image, "System", "GC").token && keep.name == "KeepAlive" &&
           signature(keep.signature, {0, 1, 1, 0x1c}) &&
           matches_array_projection(scope, member(1), Service::ArrayTypeView) &&
           matches_array_projection(scope, member(2), Service::ArrayMultiDimensionalRank);
}

}  // namespace

ir::Fact fold_array_dimension(types::InstantiationTable& table, const ir::ManagedBinding& binding,
                              const ir::Fact* args, Id count) {
    using ir::FactKind;
    if (!args || !count || args[0].kind == FactKind::Null || !binding.symbol ||
        binding.service || binding.constrained_type || binding.value.kind != Kind::I32) {
        return {};
    }
    const auto& scope = table.scope();
    const auto method = table.method(binding.symbol).definition;
    if (method.image != scope.core_library() || !scope.is_framework(method.image)) {
        return {};
    }
    // Every successful view is an SZ array. Keep the original helper and
    // KeepAlive, including the null fault and unsupported non-vector path.
    if (binding.owner.kind == Kind::Void) {
        if (count == 1 && binding.parameters.size() == 1 && binding.parameters[0].kind == Kind::Ref &&
            array_rank_query(table, binding.symbol) && binding.parameters[0].type == table.core_type("Array")) {
            return {FactKind::I32, 0};
        }
        return {};
    }
    if (binding.owner.kind != Kind::Ref || binding.owner.type != table.core_type("Array")) {
        return {};
    }
    const auto& image = scope.image(method.image);
    const auto info = image.method(method.token);
    if (info.impl_flags || info.owner != scope.find_type(method.image, "System", "Array").token) {
        return {};
    }
    const bool rank = count == 1 && binding.parameters.empty() && info.name == "get_Rank" &&
        info.flags == 0x886 && signature(info.signature, {0x20, 0, 8});
    const bool lower = count == 2 && binding.parameters.size() == 1 &&
        binding.parameters.front().kind == Kind::I32 && args[1] == ir::Fact{FactKind::I32, 0} &&
        info.name == "GetLowerBound" && info.flags == 0x86 && signature(info.signature, {0x20, 1, 8, 8});
    if (!rank && !lower) {
        return {};
    }
    // Recheck the normal short path in the signed declaration. For a
    // private rank of zero both branches fall through on dimension zero.
    const auto body = image.body(method.token);
    const auto code = il::decode(body.il);
    const auto value = rank ? 5u : 7u;
    if (body.has_eh || code.size() < value + 2 || code[0].code != Code::Ldarg || code[0].operand ||
        code[1].code != Code::Call || code[2].code != Code::Stloc || code[3].code != Code::Ldloc ||
        code[2].operand != code[3].operand || code[4].code != Code::Brtrue ||
        (lower && (code[5].code != Code::Ldarg || code[5].operand != 1 || code[6].code != Code::Brtrue)) ||
        code[value].code != Code::LdcI4 || code[value].operand != (rank ? 1u : 0u) ||
        code[value + 1].code != Code::Ret ||
        !array_rank_query(table, table.bind_method(binding.symbol, code[1].operand))) {
        return {};
    }
    for (Id i = 0; i <= value + 1; ++i) {
        if (!code[i].prefixes.empty()) {
            return {};
        }
    }
    return {FactKind::I32, code[value].operand};
}

bool reads_native_length(types::InstantiationTable& table, const ir::ManagedBinding& binding) {
    if (!binding.symbol || binding.service || !binding.parameters.empty() || binding.constrained_type ||
        binding.owner.kind != Kind::Ref || binding.value.kind != Kind::NativeInt ||
        !table.scope().core_library() || binding.owner.type != table.core_type("Array")) {
        return false;
    }
    const auto read = length_read(table, binding.symbol);
    return read && read->result == Kind::NativeInt && table.method(binding.symbol).result == binding.value.type;
}

ir::Fact fold_array_length(types::InstantiationTable& table, const ir::ManagedBinding& binding,
                          const ir::Fact& input) {
    using ir::FactKind;
    if (input.kind != FactKind::Array || !binding.symbol || binding.service ||
        !binding.parameters.empty() || binding.constrained_type || binding.owner.kind != Kind::Ref ||
        !table.scope().core_library() || binding.owner.type != table.core_type("Array") ||
        (binding.value.kind != Kind::NativeInt && binding.value.kind != Kind::I32)) {
        return {};
    }
    const auto read = length_read(table, binding.symbol);
    if (!read || binding.value.kind != read->result ||
        table.method(binding.symbol).result != binding.value.type) {
        return {};
    }
    if (read->result == Kind::NativeInt) {
        return {FactKind::NativeUInt32, input.bits};
    }
    // An overflowing checked conversion has no normal result to propagate.
    return input.bits <= INT32_MAX ? ir::Fact{FactKind::I32, input.bits} : ir::Fact{};
}

std::optional<ValueType> ArrayViewProof::local(Id index) const {
    if (local_ && index == *local_) {
        return array_;
    }
    return std::nullopt;
}

std::optional<ir::ManagedBinding> ArrayViewProof::binding(ManagedOp op, Id token, Id offset) const {
    const auto found = uses_.find(offset);
    if (found == uses_.end()) {
        return std::nullopt;
    }
    require(found->second.op == op && found->second.token == token, offset);
    return found->second.binding;
}

void ArrayViewProof::lower(ir::CheckedMethod& method) const {
    if (uses_.empty()) {
        return;
    }
    if (length_result_ != Kind::Void) {
        require(uses_.size() == 2);
        check_length_use(method, array_, length_result_, uses_.begin()->first, uses_.rbegin()->first);
    }
    for (auto& site : method.sites) {
        const auto use = uses_.find(site.il_offset);
        if (use == uses_.end()) {
            continue;
        }
        require(site.op == use->second.op && site.binding == use->second.binding, site.il_offset);
        const auto result = site.op == ManagedOp::FieldAddress
            ? ValueType{Kind::ByRef, site.binding.value.type} : site.binding.value;
        require(site.result == result, site.il_offset);
        if (site.op == ManagedOp::Call) {
            require(site.count == site.binding.parameters.size(), site.il_offset);
            continue;
        }
        // Keep the FieldId and the original IL position. The service tag
        // selects a checked view, not a pointer dereference or a MethodId.
        require(site.count == 1 && site.binding.owner == array_, site.il_offset);
        site.op = ManagedOp::Call;
        site.binding.owner = {};
        site.binding.receiver_type = 0;
        site.binding.parameters = {array_};
        site.binding.value = site.result;
    }
}

// CopyImpl keeps one of two copies of its private view live on the stack
// across two offset calculations. Verify every intervening operation and
// reject any external entry into that region or either GetType comparison.
ArrayViewProof prove_copy_impl(types::InstantiationTable& table, types::MethodId caller) {
    const auto& scope = table.scope();
    const auto source = table.method(caller).definition;
    require(identify(scope, source) == Caller::CopyImpl);
    const auto code = il::decode(scope.image(source.image).body(source.token).il);
    ArrayViewProof proof;
    proof.array_ = {Kind::Ref, table.core_type("Array")};
    const ValueType boolean{Kind::I32, table.primitive(2)};
    std::set<Id> targets;
    for (const auto& ins : code) {
        require(ins.prefixes.empty() && ins.code != Code::Switch && ins.code != Code::Leave, ins.il_offset);
        if (ins.code >= Code::Br && ins.code <= Code::BltUn) {
            targets.insert(ins.operand);
        }
    }
    const auto step = [&](std::size_t i, Code op, Id operand = unknown_offset) {
        require(i < code.size());
        const auto& ins = code[i];
        require(!targets.count(ins.il_offset) && ins.code == op &&
                (operand == unknown_offset || ins.operand == operand), ins.il_offset);
    };
    const auto add = [&](std::size_t i, Service auth, Service action, ValueType value) {
        const bool receiver = auth == Service::ObjectGetType;
        const bool field = auth == Service::ArrayComponentSize;
        const bool pair = auth == Service::TypeEquality || auth == Service::TypeInequality;
        step(i, receiver ? Code::Callvirt : field ? Code::Ldfld : Code::Call);
        const auto& ins = code[i];
        ir::ManagedBinding b;
        b.service = static_cast<Id>(action);
        b.value = value;
        b.symbol = field ? table.bind_field(caller, ins.operand) : table.bind_method(caller, ins.operand);
        const auto member = field ? table.field(b.symbol).definition : table.method(b.symbol).definition;
        require(receiver || pair ? classify_service(scope, member, {auth}) == auth
                                 : matches_array_projection(scope, member, auth), ins.il_offset);
        if (field || receiver) {
            b.owner = proof.array_;
            b.receiver_type = receiver ? proof.array_.type : 0;
        } else {
            b.parameters.assign(pair ? 2 : 1, proof.array_);
        }
        const auto op = receiver ? ManagedOp::CallVirt : field ? ManagedOp::LoadField : ManagedOp::Call;
        require(proof.uses_.emplace(ins.il_offset, ArrayViewProof::Use{op, ins.operand, b}).second);
    };
    const auto offset = [&](std::size_t i, Id arg, Id local) {
        step(i, Code::Ldarg, arg);
        add(i + 1, Service::ArrayPayload, Service::ArrayPayload, {Kind::ByRef, table.primitive(5)});
        step(i + 2, Code::Ldarg, arg + 1);
        step(i + 3, Code::ConvU);
        step(i + 4, Code::Ldloc, 3);
        step(i + 5, Code::Mul);
        step(i + 6, Code::Call);
        const auto& callee = table.method(table.bind_method(caller, code[i + 6].operand));
        require(callee.arguments.size() == 1 && callee.arguments.front() == table.primitive(5) &&
                classify_service_at(scope, source, callee.definition) == Service::AddBytesNativeUInt);
        step(i + 7, Code::Stloc, local);
    };
    Id pairs = 0, views = 0;
    for (std::size_t i = 1; i < code.size(); ++i) {
        const auto& ins = code[i];
        if (ins.code == Code::Callvirt && code[i - 1].code == Code::Ldarg &&
            code[i - 1].operand == 0 && i + 3 < code.size() && code[i + 1].code == Code::Ldarg &&
            code[i + 1].operand == 2 && code[i + 2].code == Code::Callvirt &&
            code[i + 3].code == Code::Call) {
            require(pairs < 2);
            add(i, Service::ObjectGetType, Service::ArrayTypeView, proof.array_);
            step(i + 1, Code::Ldarg, 2);
            add(i + 2, Service::ObjectGetType, Service::ArrayTypeView, proof.array_);
            add(i + 3, pairs ? Service::TypeEquality : Service::TypeInequality,
                pairs ? Service::ArraySameType : Service::ArrayDifferentType, boolean);
            ++pairs;
            i += 3;
        } else if (ins.code == Code::Call && i + 1 < code.size() && code[i + 1].code == Code::Dup &&
                   code[i - 1].code == Code::Ldarg && code[i - 1].operand == 0) {
            require(!views++);
            add(i, Service::ArrayTypeView, Service::ArrayTypeView, proof.array_);
            step(i + 1, Code::Dup);
            add(i + 2, Service::ArrayComponentSize, Service::ArrayComponentSize, {Kind::I32, table.primitive(7)});
            step(i + 3, Code::ConvU);
            step(i + 4, Code::Stloc, 3);
            step(i + 5, Code::Ldarg, 4);
            step(i + 6, Code::ConvU);
            step(i + 7, Code::Ldloc, 3);
            step(i + 8, Code::Mul);
            step(i + 9, Code::Stloc, 4);
            offset(i + 10, 0, 5);
            offset(i + 18, 2, 6);
            add(i + 26, Service::ArrayContainsReferences, Service::ArrayContainsReferences, boolean);
            i += 26;
        }
    }
    require(pairs == 2 && views == 1 && proof.uses_.size() == 11);
    return proof;
}

ArrayViewProof prove_array_views(types::InstantiationTable& table, types::MethodId caller,
                                 const std::vector<types::TypeId>& locals) {
    const auto& scope = table.scope();
    const auto& method = table.method(caller);
    const auto source = method.definition;
    const auto role = identify(scope, source);
    ArrayViewProof proof;
    if (role == Caller::Other) {
        const auto read = length_read(table, caller);
        if (!read) {
            if (scope.core_library() != source.image || !scope.is_framework(source.image)) {
                return proof;
            }
            const auto& image = scope.image(source.image);
            const auto info = image.method(source.token);
            if (!info.rva || (info.impl_flags & 3u)) return proof;
            const auto body = image.body(source.token);
            if (body.has_eh || !body.il.size) return proof;
            const auto code = il::decode(body.il);
            const auto resolve_plain_method = [&](Id operand) -> std::optional<Definition> {
                const auto tag = operand >> 24;
                if (tag == 6u) return scope.method(source.image, operand);
                if (tag == 10u) {
                    const auto parent_tag = image.tables().column(operand, 0) & 7u;
                    if (parent_tag == 0u || parent_tag == 1u) {
                        return scope.method(source.image, operand);
                    }
                }
                return std::nullopt;
            };
            bool has_type_view = false;
            for (const auto& ins : code) {
                if (ins.code == Code::Call) {
                    const auto target_def = resolve_plain_method(ins.operand);
                    if (target_def && matches_array_projection(scope, *target_def, Service::ArrayTypeView)) {
                        has_type_view = true;
                        break;
                    }
                }
            }
            if (!has_type_view) return proof;
            for (const auto loc : locals) {
                if (table.type(loc).element == 0x0fu) return proof;
            }
            if ((body.local_signature ? locals != table.locals(caller) : !locals.empty())) {
                return proof;
            }
            std::set<Id> jumps;
            for (const auto& ins : code) {
                if (ins.code == Code::Switch) {
                    jumps.insert(ins.targets.begin(), ins.targets.end());
                } else if ((ins.code >= Code::Br && ins.code < Code::Switch) || ins.code == Code::Leave) {
                    jumps.insert(ins.operand);
                }
            }
            const auto array = table.core_type("Array");
            const ValueType array_ref{Kind::Ref, array};
            const auto arg_type = [&](Id arg) -> types::TypeId {
                if (!(method.flags & 0x10u)) {
                    if (arg == 0) return method.owner;
                    return arg - 1u < method.parameters.size() ? method.parameters[arg - 1u] : 0u;
                }
                return arg < method.parameters.size() ? method.parameters[arg] : 0u;
            };
            const ValueType boolean{Kind::I32, table.primitive(2)};
            const ValueType integer{Kind::I32, table.primitive(8)};
            const ValueType u16{Kind::I32, table.primitive(7)};
            for (std::size_t i = 0; i < code.size(); ++i) {
                const auto& ins = code[i];
                if (ins.code != Code::Call) continue;
                const auto target_def = resolve_plain_method(ins.operand);
                if (!target_def || !matches_array_projection(scope, *target_def, Service::ArrayTypeView)) {
                    continue;
                }
                if (!i || i + 1 >= code.size() || !code[i - 1].prefixes.empty() ||
                    !ins.prefixes.empty() || !code[i + 1].prefixes.empty() ||
                    jumps.count(ins.il_offset) || jumps.count(code[i + 1].il_offset) ||
                    code[i - 1].code != Code::Ldarg || arg_type(code[i - 1].operand) != array) {
                    return {};
                }
                const auto& next = code[i + 1];
                const auto next_tag = next.operand >> 24;
                Service query = Service::Managed;
                ManagedOp next_op = ManagedOp::Call;
                ValueType result{};
                if (next.code == Code::Call) {
                    const auto next_def = resolve_plain_method(next.operand);
                    if (!next_def) return {};
                    if (matches_array_projection(scope, *next_def, Service::ArrayIsVector)) {
                        query = Service::ArrayIsVector;
                        result = boolean;
                    } else if (matches_array_projection(scope, *next_def, Service::ArrayMultiDimensionalRank)) {
                        query = Service::ArrayMultiDimensionalRank;
                        result = integer;
                    } else if (matches_array_projection(scope, *next_def, Service::ArrayContainsReferences)) {
                        query = Service::ArrayContainsReferences;
                        result = boolean;
                    } else {
                        return {};
                    }
                } else if (next.code == Code::Ldfld && (next_tag == 4u || next_tag == 10u)) {
                    const auto field_id = table.bind_field(caller, next.operand);
                    if (!matches_array_projection(scope, table.field(field_id).definition,
                                                  Service::ArrayComponentSize)) {
                        return {};
                    }
                    query = Service::ArrayComponentSize;
                    next_op = ManagedOp::LoadField;
                    result = u16;
                } else {
                    return {};
                }
                proof.array_ = array_ref;
                ir::ManagedBinding view_b;
                view_b.symbol = table.bind_method(caller, ins.operand);
                view_b.parameters = {array_ref};
                view_b.value = array_ref;
                view_b.service = static_cast<Id>(Service::ArrayTypeView);
                if (!proof.uses_.emplace(ins.il_offset,
                                         ArrayViewProof::Use{ManagedOp::Call, ins.operand, view_b}).second) {
                    return {};
                }
                ir::ManagedBinding query_b;
                if (next_op == ManagedOp::Call) {
                    query_b.symbol = table.bind_method(caller, next.operand);
                    query_b.parameters = {array_ref};
                } else {
                    query_b.symbol = table.bind_field(caller, next.operand);
                    query_b.owner = array_ref;
                }
                query_b.value = result;
                query_b.service = static_cast<Id>(query);
                if (!proof.uses_.emplace(next.il_offset,
                                         ArrayViewProof::Use{next_op, next.operand, query_b}).second) {
                    return {};
                }
                ++i;
            }
            return proof;
        }
        require(locals == table.locals(caller));
        proof.array_ = {Kind::Ref, method.owner};
        proof.length_result_ = read->result;
        ir::ManagedBinding cast;
        cast.symbol = read->projection;
        cast.parameters = {proof.array_};
        cast.value = proof.array_;
        cast.service = static_cast<Id>(Service::ArrayRawView);
        proof.uses_.emplace(read->projection_offset,
                            ArrayViewProof::Use{ManagedOp::Call, read->projection_token, cast});
        ir::ManagedBinding field;
        field.symbol = read->field;
        field.owner = proof.array_;
        field.value = {Kind::I32, table.primitive(9)};
        field.service = static_cast<Id>(Service::ArrayLength);
        proof.uses_.emplace(read->field_offset,
                            ArrayViewProof::Use{ManagedOp::LoadField, read->field_token, field});
        return proof;
    }
    const auto body = scope.image(source.image).body(source.token);
    require(!body.has_eh && locals == table.locals(caller));
    if (role == Caller::CopyImpl) {
        return prove_copy_impl(table, caller);
    }
    const auto code = il::decode(body.il);
    const auto array = table.core_type("Array");
    proof.array_ = {Kind::Ref, array};
    if (role == Caller::UnsafeArrayAsSpan) {
        require(method.arguments.size() == 1);
        const auto elem = method.arguments.front();
        const auto& et = table.type(elem);
        const bool fixed_prim = !et.open_definition && et.arguments.empty() &&
            ((et.element >= 0x02u && et.element <= 0x0du) || et.element == 0x18u || et.element == 0x19u) &&
            table.primitive(et.element) == elem;
        require(fixed_prim && locals.size() == 1 && locals[0] == method.result &&
                code.size() == 12 && body.il.size == 33u);
        for (const auto& ins : code) {
            require(ins.prefixes.empty(), ins.il_offset);
        }
        require(code[0].code == Code::Ldarg && code[0].operand == 0 &&
                code[1].code == Code::Call && code[1].il_offset == 0x01u &&
                code[2].code == Code::Call && code[2].il_offset == 0x06u &&
                (code[2].operand >> 24) == 0x2bu &&
                code[3].code == Code::Ldarg && code[3].operand == 0 &&
                code[4].code == Code::Callvirt &&
                code[5].code == Code::Newobj &&
                code[6].code == Code::Stloc && code[6].operand == 0 &&
                code[7].code == Code::Ldloca && code[7].operand == 0 &&
                code[8].code == Code::Ldarg && code[8].operand == 1 &&
                code[9].code == Code::Ldarg && code[9].operand == 2 &&
                code[10].code == Code::Call &&
                code[11].code == Code::Ret);
        const auto byte_type = table.primitive(5);
        ir::ManagedBinding payload_b;
        payload_b.symbol = table.bind_method(caller, code[1].operand);
        require(matches_array_projection(scope, table.method(payload_b.symbol).definition, Service::ArrayPayload),
                code[1].il_offset);
        payload_b.parameters = {proof.array_};
        payload_b.value = {Kind::ByRef, byte_type};
        payload_b.service = static_cast<Id>(Service::ArrayPayload);
        require(proof.uses_.emplace(code[1].il_offset,
                                    ArrayViewProof::Use{ManagedOp::Call, code[1].operand, payload_b}).second);
        ir::ManagedBinding cast_b;
        cast_b.symbol = table.bind_method(caller, code[2].operand);
        const auto& cast_callee = table.method(cast_b.symbol);
        require(cast_callee.arguments.size() == 2 && cast_callee.arguments[0] == byte_type &&
                cast_callee.arguments[1] == elem &&
                classify_service(scope, cast_callee.definition, {Service::ReinterpretByRef}) ==
                    Service::ReinterpretByRef, code[2].il_offset);
        cast_b.parameters = {{Kind::ByRef, byte_type}};
        cast_b.value = {Kind::ByRef, elem};
        cast_b.service = static_cast<Id>(Service::ArrayElementReinterpret);
        require(proof.uses_.emplace(code[2].il_offset,
                                    ArrayViewProof::Use{ManagedOp::Call, code[2].operand, cast_b}).second);
        const auto& len_m = table.method(table.bind_method(caller, code[4].operand));
        const auto& ctor_m = table.method(table.bind_method(caller, code[5].operand));
        const auto& slice_m = table.method(table.bind_method(caller, code[10].operand));
        const auto i32_t = table.primitive(8);
        require(len_m.owner == array && len_m.parameters.empty() && len_m.result == i32_t &&
                ctor_m.owner == method.result && ctor_m.parameters.size() == 2 &&
                ctor_m.parameters[0] == table.byref(elem) && ctor_m.parameters[1] == i32_t &&
                slice_m.owner == method.result && slice_m.parameters.size() == 2 &&
                slice_m.parameters[0] == i32_t && slice_m.parameters[1] == i32_t &&
                slice_m.result == method.result);
        return proof;
    }
    if (role == Caller::BufferBlockCopy || role == Caller::BufferGetByte || role == Caller::BufferSetByte) {
        std::set<Id> targets;
        for (const auto& ins : code) {
            require(ins.prefixes.empty() && ins.code != Code::Switch && ins.code != Code::Leave, ins.il_offset);
            if (ins.code >= Code::Br && ins.code <= Code::BltUn) {
                targets.insert(ins.operand);
            }
        }
        const auto byte_type = table.primitive(5);
        const auto step = [&](std::size_t i, Code op, Id operand = unknown_offset, bool allow_target = false) {
            require(i < code.size());
            const auto& ins = code[i];
            require((allow_target || !targets.count(ins.il_offset)) && ins.code == op &&
                    (operand == unknown_offset || ins.operand == operand), ins.il_offset);
        };
        const auto add_payload = [&](std::size_t i) {
            step(i, Code::Call);
            const auto& ins = code[i];
            ir::ManagedBinding b;
            b.symbol = table.bind_method(caller, ins.operand);
            require(matches_array_projection(scope, table.method(b.symbol).definition, Service::ArrayPayload),
                    ins.il_offset);
            b.parameters = {proof.array_};
            b.value = {Kind::ByRef, byte_type};
            b.service = static_cast<Id>(Service::ArrayPayload);
            require(proof.uses_.emplace(ins.il_offset, ArrayViewProof::Use{ManagedOp::Call, ins.operand, b}).second);
        };
        if (role == Caller::BufferGetByte || role == Caller::BufferSetByte) {
            const bool get = role == Caller::BufferGetByte;
            const std::size_t tail = get ? 6u : 7u;
            require(locals.empty() && code.size() >= tail + 3u);
            step(0, Code::Ldarg, 1, true);
            step(1, Code::Ldarg, 0);
            step(2, Code::Call);
            const auto byte_len = table.method(table.bind_method(caller, code[2].operand)).definition;
            require(byte_len.image == source.image &&
                    scope.image(source.image).method(byte_len.token).owner ==
                        scope.find_type(source.image, "System", "Buffer").token &&
                    scope.image(source.image).method(byte_len.token).name == "ByteLength", code[2].il_offset);
            const std::size_t t = code.size() - tail;
            step(t, Code::Ldarg, 0, true);
            add_payload(t + 1);
            step(t + 2, Code::Ldarg, 1);
            step(t + 3, Code::Call);
            const auto& add_callee = table.method(table.bind_method(caller, code[t + 3].operand));
            require(add_callee.arguments.size() == 1 && add_callee.arguments.front() == byte_type &&
                    classify_service_at(scope, source, add_callee.definition) == Service::AddInt32,
                    code[t + 3].il_offset);
            if (get) {
                step(t + 4, Code::LdindU1);
                step(t + 5, Code::Ret);
            } else {
                step(t + 4, Code::Ldarg, 2);
                step(t + 5, Code::StindI1);
                step(t + 6, Code::Ret);
            }
            for (std::size_t i = 0; i < t; ++i) {
                if (code[i].code == Code::Call) {
                    const auto def = table.method(table.bind_method(caller, code[i].operand)).definition;
                    require(!matches_array_projection(scope, def, Service::ArrayPayload), code[i].il_offset);
                }
            }
            require(proof.uses_.size() == 1);
            return proof;
        }
        require(code.size() >= 11u);
        const std::size_t t = code.size() - 11u;
        const auto check_offset = [&](std::size_t i, Id arg, Id loc, bool allow_target) {
            step(i, Code::Ldarg, arg, allow_target);
            add_payload(i + 1);
            step(i + 2, Code::Ldloc, loc);
            step(i + 3, Code::Call);
            const auto& add_callee = table.method(table.bind_method(caller, code[i + 3].operand));
            require(add_callee.arguments.size() == 1 && add_callee.arguments.front() == byte_type &&
                    classify_service_at(scope, source, add_callee.definition) == Service::AddBytesNativeUInt,
                    code[i + 3].il_offset);
        };
        check_offset(t, 2, 4, true);
        check_offset(t + 4, 0, 3, false);
        step(t + 8, Code::Ldloc, 2);
        step(t + 9, Code::Call);
        const auto& move_callee = table.method(table.bind_method(caller, code[t + 9].operand));
        require(move_callee.arguments.size() == 1 && move_callee.arguments.front() == byte_type &&
                move_callee.definition.image == source.image &&
                scope.image(source.image).method(move_callee.definition.token).owner ==
                    scope.find_type(source.image, "System", "Buffer").token &&
                scope.image(source.image).method(move_callee.definition.token).name == "Memmove",
                code[t + 9].il_offset);
        step(t + 10, Code::Ret);
        for (std::size_t i = 0; i < t; ++i) {
            if (code[i].code == Code::Call) {
                const auto def = table.method(table.bind_method(caller, code[i].operand)).definition;
                require(!matches_array_projection(scope, def, Service::ArrayPayload), code[i].il_offset);
            }
        }
        require(proof.uses_.size() == 2);
        return proof;
    }
    const auto support = [&](std::string_view name) {
        return scope.find_type(source.image, "System.Runtime.CompilerServices", name);
    };
    if (role == Caller::Copy) {
        for (Id i = 0; i < locals.size(); ++i) {
            const auto& type = table.type(locals[i]);
            if (type.element == 0x0f) {
                require(!proof.local_ && type.arguments.size() == 1 &&
                        table.type(type.arguments.front()).definition == support("MethodTable"));
                proof.local_ = i;
            }
        }
        require(proof.local_.has_value());
    }
    Id first_target = unknown_offset;
    for (const auto& ins : code) {
        require(ins.prefixes.empty(), ins.il_offset);
        if (ins.code >= Code::Br && ins.code <= Code::BltUn) {
            first_target = std::min(first_target, ins.operand);
        } else {
            require(ins.code != Code::Switch && ins.code != Code::Leave, ins.il_offset);
        }
    }
    const auto inside = [&](std::size_t i) {
        // Every jump must land after the entire chain. This also proves
        // that no path reaches a local use without its unique assignment.
        require(i < code.size() && code[i].il_offset < first_target);
    };
    const auto argument = [&](std::size_t i) {
        require(i < code.size() && code[i].code == Code::Ldarg);
        const auto arg = code[i].operand;
        require(arg < method.parameters.size() && method.parameters[arg] == array, code[i].il_offset);
    };
    const auto add = [&](std::size_t i, Service operation, ManagedOp op, ValueType result) {
        inside(i);
        const auto& ins = code[i];
        ir::ManagedBinding binding;
        Definition member;
        if (op == ManagedOp::Call) {
            require(ins.code == Code::Call, ins.il_offset);
            binding.symbol = table.bind_method(caller, ins.operand);
            const auto& callee = table.method(binding.symbol);
            member = callee.definition;
            if (operation == Service::ArrayRawView) {
                require(callee.arguments.size() == 1 &&
                        table.type(callee.arguments.front()).definition == support("RawArrayData"), ins.il_offset);
            }
            binding.parameters.assign(operation == Service::ArraySameType ? 2 : 1, proof.array_);
        } else {
            require(ins.code == (op == ManagedOp::FieldAddress ? Code::Ldflda : Code::Ldfld), ins.il_offset);
            binding.symbol = table.bind_field(caller, ins.operand);
            member = table.field(binding.symbol).definition;
            binding.owner = proof.array_;
        }
        require(matches_array_projection(scope, member, operation), ins.il_offset);
        binding.value = result;
        binding.service = static_cast<Id>(operation);
        require(proof.uses_.emplace(ins.il_offset, ArrayViewProof::Use{op, ins.operand, binding}).second);
    };
    const ValueType boolean{Kind::I32, table.primitive(2)};
    const ValueType integer{Kind::I32, table.primitive(8)};
    std::size_t stored = 0, loaded = 0, payloads = 0;
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto& ins = code[i];
        if (proof.local_ && ins.operand == *proof.local_) {
            require(ins.code != Code::Ldloca, ins.il_offset);
            if (ins.code == Code::Stloc) {
                // The only assignment and its first use must be consecutive.
                require(!stored++ && i >= 2 && i + 4 < code.size(), ins.il_offset);
                argument(i - 2);
                add(i - 1, Service::ArrayTypeView, ManagedOp::Call, proof.array_);
                inside(i);
                inside(i + 1);
                require(code[i + 1].code == Code::Ldloc && code[i + 1].operand == *proof.local_);
                inside(i + 2);
                argument(i + 2);
                add(i + 3, Service::ArrayTypeView, ManagedOp::Call, proof.array_);
                add(i + 4, Service::ArraySameType, ManagedOp::Call, boolean);
                i += 4;
                continue;
            }
            if (ins.code == Code::Ldloc) {
                require(stored == 1 && loaded < 3, ins.il_offset);
                if (loaded == 0) {
                    add(i + 1, Service::ArrayIsVector, ManagedOp::Call, boolean);
                } else if (loaded == 1) {
                    add(i + 1, Service::ArrayComponentSize, ManagedOp::LoadField, {Kind::I32, table.primitive(7)});
                } else {
                    add(i + 1, Service::ArrayContainsReferences, ManagedOp::Call, boolean);
                }
                ++loaded;
                ++i;
                continue;
            }
        }
        if (ins.code != Code::Call || !i) {
            continue;
        }
        const auto& callee = table.method(table.bind_method(caller, ins.operand));
        if (matches_array_projection(scope, callee.definition, Service::ArrayTypeView)) {
            if (proof.local_ && i + 1 < code.size() && code[i + 1].code == Code::Stloc &&
                code[i + 1].operand == *proof.local_) {
                continue; // The adjacent local assignment checks the complete chain.
            }
            if (role == Caller::ElementSize) {
                require(locals.empty() && code.size() == 4 && i == 1 && code[3].code == Code::Ret, ins.il_offset);
                argument(0);
                add(1, Service::ArrayTypeView, ManagedOp::Call, proof.array_);
                add(2, Service::ArrayComponentSize, ManagedOp::LoadField, {Kind::I32, table.primitive(7)});
                i = 2;
                continue;
            }
            require(role == Caller::Rank, ins.il_offset);
            argument(i - 1);
            add(i, Service::ArrayTypeView, ManagedOp::Call, proof.array_);
            add(++i, Service::ArrayMultiDimensionalRank, ManagedOp::Call, integer);
        } else if (matches_array_projection(scope, callee.definition, Service::ArrayRawView)) {
            argument(i - 1);
            add(i, Service::ArrayRawView, ManagedOp::Call, proof.array_);
            require(role == Caller::Copy);
            add(++i, Service::ArrayPayload, ManagedOp::FieldAddress, {Kind::I32, table.primitive(5)});
            ++payloads;
        }
    }
    if (role == Caller::Copy) {
        require(stored == 1 && loaded == 3 && payloads == 2 && proof.uses_.size() == 10);
    } else {
        require(proof.uses_.size() == 2);
    }
    return proof;
}

bool valid_array_element_reinterpret_site(const types::InstantiationTable& table, std::uint32_t caller,
                                          const ir::ManagedSite& site, const ir::CheckedMethod* checked) {
    const auto& scope = table.scope();
    const auto& method = table.method(caller);
    const auto& b = site.binding;
    if (identify(scope, method.definition) != Caller::UnsafeArrayAsSpan ||
        method.arguments.size() != 1 || site.il_offset != 0x06u ||
        site.op != ManagedOp::Call || b.service != static_cast<Id>(Service::ArrayElementReinterpret) ||
        site.count != 1 || site.source != site.destination || !(site.result == b.value) ||
        !b.symbol || !(b.owner == ValueType{}) || b.constrained_type || b.receiver_type ||
        b.constructor || b.delegate || b.function || b.string_length != UINT32_MAX ||
        b.writes_last_argument || b.writes_receiver || b.numeric != ir::Numeric::None ||
        b.unaligned || b.readonly_element || b.transfer != ir::CallTransfer::Normal ||
        b.vararg_start != UINT32_MAX || b.returns_typed_reference || b.argument_frame ||
        b.nonzero_result || b.host_callback || b.readonly_field || b.readonly_receiver ||
        b.parameters.size() != 1) {
        return false;
    }
    const auto elem = method.arguments.front();
    const auto& et = table.type(elem);
    const bool fixed_prim = !et.open_definition && et.arguments.empty() &&
        ((et.element >= 0x02u && et.element <= 0x0du) || et.element == 0x18u || et.element == 0x19u);
    if (!fixed_prim) return false;
    const auto input = b.parameters.front();
    if (input.kind != Kind::ByRef || input.readonly_byref || !input.type ||
        table.type(input.type).element != 0x05u ||
        !(b.value == ValueType{Kind::ByRef, elem, false})) {
        return false;
    }
    const auto& callee = table.method(b.symbol);
    if (callee.arguments.size() != 2 || callee.arguments[0] != input.type ||
        callee.arguments[1] != elem ||
        classify_service(scope, callee.definition, {Service::ReinterpretByRef}) !=
            Service::ReinterpretByRef) {
        return false;
    }
    bool rooted = false;
    for (const auto& root : site.roots) {
        if (root.slot > site.source) return false;
        if (root.slot != site.source) continue;
        if (rooted || !(root.value == input)) return false;
        rooted = true;
    }
    if (!rooted) return false;
    if (!checked) return true;
    Id pos = unknown_offset;
    for (Id i = 0; i < checked->instructions.size(); ++i) {
        const auto& ins = checked->instructions[i];
        if (ins.op != ir::Op::Managed || ins.il_offset != site.il_offset) continue;
        if (ins.y >= checked->sites.size()) return false;
        const auto& s = checked->sites[ins.y];
        if (s.op == site.op && s.binding == site.binding && s.source == site.source &&
            s.destination == site.destination && s.count == site.count && s.result == site.result) {
            if (pos != unknown_offset) return false;
            pos = i;
        }
    }
    if (pos == unknown_offset || pos == 0) return false;
    const auto& blocks = checked->blocks;
    const auto after = std::upper_bound(blocks.begin(), blocks.end(), pos - 1u,
        [](Id idx, const ir::Block& blk) { return idx < blk.first; });
    if (after == blocks.begin()) return false;
    const auto& blk = *(after - 1);
    if (blk.count < 2u || (pos - 1u) - blk.first > blk.count - 2u) return false;
    const auto& prev_ins = checked->instructions[pos - 1u];
    if (prev_ins.op != ir::Op::Managed || prev_ins.y >= checked->sites.size()) return false;
    const auto& prev = checked->sites[prev_ins.y];
    return prev.il_offset == 0x01u && prev.il_offset == prev_ins.il_offset &&
           prev.op == ManagedOp::Call &&
           prev.binding.service == static_cast<Id>(Service::ArrayPayload) &&
           prev.destination == site.source;
}

}  // namespace novaclr::bcl::net10
