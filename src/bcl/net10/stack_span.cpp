#include "stack_span.h"

#include "il/decode.h"
#include "il/element_coverage.h"

#include <algorithm>
#include <initializer_list>
#include <map>
#include <set>

namespace novaclr::bcl::net10 {
namespace {

using types::InstantiationTable;
using types::MethodId;
constexpr std::uint32_t read_string = 0x060091b3;

bool matches(Bytes bytes, std::initializer_list<std::uint8_t> signature) {
    return bytes.size == signature.size() && std::equal(signature.begin(), signature.end(), bytes.data);
}

// FrameworkInput authenticates the complete 10.0.14 win-x64 bodies. These
// offsets cover the sole straight-line stack buffer allocation, its size
// relationship, the constructor consumer and the destination span local.
bool site(const InstantiationTable& table, MethodId caller, std::uint32_t offset) {
    const auto& method = table.method(caller);
    const auto def = method.definition;
    const auto& scope = table.scope();
    if (def.token == read_string) {
        if (offset != 0x36 || scope.core_library() != def.image || !scope.is_framework(def.image) ||
            !method.arguments.empty() ||
            table.type(method.owner).definition != scope.find_type(def.image, "System.IO", "BinaryReader")) {
            return false;
        }
        // The original reader allocates a single 128-byte temporary span.
        const auto& image = scope.image(def.image);
        const auto info = image.method(def.token);
        const auto body = image.body(def.token);
        return info.name == "ReadString" && info.flags == 0x1c6 && !info.impl_flags &&
               matches(info.signature, {0x20, 0, 0x0e}) && !body.has_eh && body.il.size == 0x12a &&
               matches({body.il.data + 0x30, 19}, {
                   0x20, 0x80, 0, 0, 0, 0xe0, 0xfe, 0x0f,
                   0x20, 0x80, 0, 0, 0, 0x73, 0x10, 0, 0, 0x0a, 0x0b
               });
    }
    if (scope.core_library() != def.image || !scope.is_framework(def.image) ||
        (def.token != 0x06000a02 && def.token != 0x06000a16) || !method.arguments.empty() ||
        table.type(method.owner).definition != scope.find_type(def.image, "System", "String")) {
        return false;
    }
    const auto& image = scope.image(def.image);
    const auto info = image.method(def.token);
    if (info.flags != 0x91 || info.impl_flags) {
        return false;
    }
    if (def.token == 0x06000a16) {
        // JoinCore(ReadOnlySpan<char>, ReadOnlySpan<object>) has two
        // earlier returns. Every fallthrough enters the entire producer.
        const auto body = image.body(def.token);
        return offset == 0x40 && info.name == "JoinCore" &&
               matches(info.signature, {0, 2, 0x0e, 0x15, 0x11, 0x87, 0, 1, 3, 0x15, 0x11, 0x87, 0, 1, 0x1c}) &&
               !body.has_eh && body.il.size == 0xa2 &&
               matches({body.il.data + 0x3a, 19}, {
                   0x20, 0, 2, 0, 0, 0xe0, 0xfe, 0x0f,
                   0x20, 0, 1, 0, 0, 0x73, 9, 0, 0, 0x0a, 0x0c
               });
    }
    if (offset != 0x11 || info.name != "FormatHelper" ||
        !matches(info.signature, {0, 3, 0x0e, 0x12, 0x85, 0x90, 0x0e, 0x15, 0x11, 0x87, 0, 1, 0x1c})) {
        return false;
    }
    const auto body = image.body(def.token);
    if (body.has_eh || body.il.size != 0x55 ||
        !matches({body.il.data + 0x0b, 19}, {
            0x20, 0, 2, 0, 0, 0xe0, 0xfe, 0x0f,    // 512 bytes, conv.u, localloc
            0x20, 0, 1, 0, 0, 0x73, 9, 0, 0, 0x0a, 0x0b  // 256 chars, newobj, stloc.1
        })) {
        return false;
    }
    return true;
}

MethodId prove(InstantiationTable& table, MethodId caller, std::uint32_t offset) {
    if (!site(table, caller, offset)) {
        return 0;
    }
    const auto def = table.method(caller).definition;
    const auto& scope = table.scope();
    const auto& image = scope.image(def.image);
    const bool bytes = def.token == read_string;
    const auto element = table.primitive(bytes ? 5 : 3);
    const auto target = table.bind_method(caller, bytes ? 0x0a000010 : 0x0a000009);
    const auto& ctor = table.method(target);
    const auto& span = table.type(ctor.owner);
    const auto locals = table.locals(caller);
    if (!(ctor.definition == types::Definition{def.image, 0x06001e76}) ||
        !(span.definition == scope.find_type(def.image, "System", "Span`1")) ||
        span.arguments.size() != 1 || span.arguments[0] != element ||
        !ctor.arguments.empty() || ctor.parameters.size() != 2 ||
        ctor.parameters[1] != table.primitive(8) || table.type(ctor.result).element != 1 ||
        (def.token == 0x06000a16 ? locals.size() != 5 || locals[2] != ctor.owner
                                 : locals.size() != (bytes ? 7u : 2u) || locals[1] != ctor.owner)) {
        return 0;
    }
    const auto& pointer = table.type(ctor.parameters[0]);
    const auto constructor = image.method(ctor.definition.token);
    if (pointer.element != 0x0f || pointer.arguments.size() != 1 ||
        table.type(pointer.arguments[0]).element != 1 || constructor.name != ".ctor" ||
        constructor.owner != span.definition.token || constructor.flags != 0x1886 ||
        constructor.impl_flags != 0x100 || !matches(constructor.signature, {0x20, 2, 1, 0x0f, 1, 8})) {
        return 0;
    }
    // The pointer is used only by the reference field store. The original
    // managed GC-shape and length checks remain before it in this body.
    const auto init = image.body(ctor.definition.token);
    if (init.has_eh || init.local_signature || !matches(init.il, {
        0x28, 0xb4, 4, 0, 0x2b, 0x2c, 0x0f, 0xd0, 4, 0, 0, 0x1b, 0x28, 0x81, 0x0a, 0, 6,
        0x28, 0x48, 0x24, 0, 6, 4, 0x16, 0x2f, 5, 0x28, 0x4a, 0x24, 0, 6,
        2, 3, 0x7d, 0x23, 8, 0, 0x0a, 2, 4, 0x7d, 0x50, 9, 0, 0x0a, 0x2a
    })) {
        return 0;
    }
    const auto& reference = table.field(table.bind_field(target, 0x0a000823));
    const auto& length = table.field(table.bind_field(target, 0x0a000950));
    return reference.owner == ctor.owner && reference.value == table.byref(element) &&
           length.owner == ctor.owner && length.value == table.primitive(8) ? target : 0;
}

// A byref to the temporary span may only feed a pure query of the length
// that the authenticated pointer constructor stored. It cannot inspect the
// payload, even when the caller omitted initlocals. Bind both operands in
// the same closed Span<T> so a field token never crosses an image or owner.
bool scalar_span_query(const InstantiationTable& table, types::TypeId owner,
                       MethodId constructor, MethodId query) {
    using il::Code;
    const auto& target = table.method(query);
    const auto& build = table.method(constructor);
    const auto kind = table.type(target.result).element;
    if (target.owner != owner || target.definition.image != build.definition.image ||
        (target.flags & 0x10) || !target.arguments.empty() || !target.parameters.empty() ||
        (kind != 8 && kind != 2)) {
        return false;
    }
    const auto& image = table.scope().image(target.definition.image);
    const auto info = image.method(target.definition.token);
    if (!info.rva || (info.impl_flags & 3) != 0) return false;
    const auto body = image.body(target.definition.token);
    if (body.has_eh || body.local_signature || body.il.size > 32) return false;
    const auto code = il::decode(body.il);
    if ((kind == 8 ? code.size() != 3 : code.size() != 5) ||
        code[0].code != Code::Ldarg || code[0].operand || code[1].code != Code::Ldfld ||
        code.back().code != Code::Ret ||
        (kind == 2 && (code[2].code != Code::LdcI4 || code[2].operand || code[3].code != Code::Ceq))) {
        return false;
    }
    for (const auto& ins : code) {
        if (!ins.prefixes.empty()) return false;
    }
    const auto init = il::decode(image.body(build.definition.token).il);
    const auto end = init.size();
    return end >= 4 && init[end - 4].code == Code::Ldarg && !init[end - 4].operand &&
           init[end - 3].code == Code::Ldarg && init[end - 3].operand == 2 &&
           init[end - 2].code == Code::Stfld && init[end - 2].operand == code[1].operand &&
           init[end - 1].code == Code::Ret;
}

bool indexed_reference(const InstantiationTable& table, types::TypeId owner, types::Definition getter) {
    const auto& type = table.type(owner);
    if (getter.image != type.definition.image) return false;
    const auto info = table.scope().image(getter.image).method(getter.token);
    // The authenticated Span<T> indexer is the special-name instance
    // member (int32) -> !0&. Neither a user-declared member nor a method
    // returning a reference to a different type meets this contract.
    return info.owner == type.definition.token && (info.flags & 0x810) == 0x800 &&
           matches(info.signature, {0x20, 1, 0x10, 0x13, 0, 8});
}

// A by-value copy of the span can update its elements but cannot replace
// the caller's descriptor. Reject any use of the argument except taking
// its address immediately before a checked element access. All other inputs
// and the result are scalars. Re-run this proof on publication.
bool summarize_argument(const InstantiationTable& table, MethodId method, std::uint32_t count,
                        std::uint32_t parent, il::ElementSummary& summary,
                        std::vector<std::uint32_t>& indices) {
    const auto& target = table.method(method);
    if (target.parameters.empty() || !(target.flags & 0x10) || target.vararg ||
        !target.arguments.empty() || !table.type(target.owner).arguments.empty()) return false;
    const auto result = table.type(target.result).element;
    if (result != 1 && result != 8) return false;
    const auto arg = target.parameters.size() - 1;
    for (std::size_t i = 0; i < arg; ++i) {
        if (table.type(target.parameters[i]).element != 8) return false;
    }
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto owner = target.parameters.back();
    const auto& span = table.type(owner);
    if (!core || !scope.is_framework(*core) || span.arguments.size() != 1 ||
        span.definition != scope.find_type(*core, "System", "Span`1")) return false;
    const auto element = table.type(span.arguments.front()).element;
    if (element != 3 && element != 5) return false;
    const auto def = target.definition;
    const auto& image = scope.image(def.image);
    const auto info = image.method(def.token);
    if (!info.rva || (info.impl_flags & 3) != 0) return false;
    const auto body = image.body(def.token);
    // Keep this one-level preflight bounded independently of the full
    // verifier. Larger callees require a budgeted interprocedural pass.
    constexpr std::uint32_t max_summary_bytes = 2048;
    if (body.has_eh || body.il.size > max_summary_bytes) return false;
    const auto code = il::decode(body.il);
    const auto accepts = [&](std::uint32_t member) {
        // The caller's constructor and callee's getter must have the
        // very same closed TypeSpec in this image. During callee projection
        // the checked site supplies its already-bound owner instead.
        if ((member >> 24) != 0x0a) return false;
        if (parent) {
            if (image.tables().column(member, 0) != parent) return false;
            const auto token = scope.find_declaration(def.image, member, span.definition, false);
            if (!indexed_reference(table, owner, {*core, token})) return false;
        }
        return true;
    };
    return il::summarize_elements(code, arg, count, element == 3 ? 2 : 1, accepts, summary, indices);
}

// The IL verifier still checks every instruction and all call signatures.
// Here we prove where the untyped pointer can go, including later uses of
// the span local. Re-run the same checks over bound sites before publication.
template<class Resolve>
StackWindow metadata_window(const InstantiationTable& table, MethodId caller,
                        const std::vector<types::TypeId>& locals, Resolve resolve) {
    using il::Code;
    const auto& scope = table.scope();
    const auto core = scope.core_library();
    const auto def = table.method(caller).definition;
    if (!core || !scope.is_framework(*core) || locals.empty()) {
        return {};
    }
    const auto body = scope.image(def.image).body(def.token);
    constexpr std::uint8_t allocation[] = {0xfe, 0x0f};
    if (body.has_eh || body.il.size < sizeof(allocation) ||
        std::search(body.il.data, body.il.data + body.il.size, allocation,
                    allocation + sizeof(allocation)) == body.il.data + body.il.size) {
        return {};
    }
    const auto code = il::decode(body.il);
    std::size_t pos = 0;
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto op = code[i].code;
        if (op == Code::Leave || op == Code::Jmp || !code[i].prefixes.empty()) {
            return {};
        }
        if (op == Code::Localloc) {
            if (pos || i < 2) {
                return {};
            }
            pos = i;
        }
    }
    if (!pos || pos + 3 >= code.size() || code[pos - 2].code != Code::LdcI4 ||
        code[pos - 1].code != Code::ConvU || code[pos + 1].code != Code::LdcI4 ||
        code[pos + 2].code != Code::Newobj || code[pos + 3].code != Code::Stloc) {
        return {};
    }
    // Allocation and publication form one indivisible fallthrough. Edges
    // may stay on either side, including an early return before allocation.
    // No branch may skip the store, re-enter the producer or target only
    // the invocation half of an address/query pair.
    std::set<std::uint32_t> targets;
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto branch = [&](std::uint32_t offset) {
            targets.insert(offset);
            return i < pos - 2 ? offset <= code[pos - 2].il_offset
                               : offset > code[pos + 3].il_offset;
        };
        if (code[i].code == Code::Switch) {
            for (const auto target : code[i].targets) {
                if (!branch(target)) return {};
            }
        } else if (code[i].code >= Code::Br && code[i].code < Code::Switch &&
                   !branch(code[i].operand)) {
            return {};
        }
    }
    const auto local = code[pos + 3].operand;
    if (local >= locals.size() || !locals[local]) {
        return {};
    }
    const auto owner = locals[local];
    const auto& span = table.type(owner);
    if (span.arguments.size() != 1 || span.definition != scope.find_type(*core, "System", "Span`1")) {
        return {};
    }
    const auto element = span.arguments.front();
    const auto kind = table.type(element).element;
    const auto count = code[pos + 1].operand;
    const auto width = kind == 3 ? 2u : 1u;
    if ((kind != 3 && kind != 5) || count > INT32_MAX / width ||
        code[pos - 2].operand != count * width) {
        return {};
    }
    const auto constructor = resolve(code[pos + 2], ir::ManagedOp::NewObject);
    if (!constructor) {
        return {};
    }
    const auto& ctor = table.method(constructor);
    if (ctor.owner != owner || ctor.definition != types::Definition{*core, 0x06001e76} ||
        !ctor.arguments.empty() || ctor.parameters.size() != 2 || table.type(ctor.result).element != 1 ||
        table.type(ctor.parameters[0]).element != 0x0f || table.type(ctor.parameters[1]).element != 8) {
        return {};
    }
    std::vector<il::ElementAccess> elements;
    std::map<MethodId, il::ElementSummary> summaries;
    StackWindow window{code[pos].il_offset, code[pos + 2].il_offset, constructor, element, count, {}, {}};
    bool read = false;
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto op = code[i].code;
        if ((op != Code::Ldloc && op != Code::Stloc && op != Code::Ldloca) ||
            code[i].operand != local || i == pos + 3) {
            continue;
        }
        if (i <= pos + 3 || i + 1 >= code.size()) return {};
        const auto& next = code[i + 1];
        if (op == Code::Ldloc) {
            if (next.code != Code::Call || targets.count(next.il_offset) ||
                (next.operand >> 24) != 6 || (code[pos + 2].operand >> 24) != 0x0a) return {};
            const auto callee = resolve(next, ir::ManagedOp::Call);
            if (!callee) return {};
            const auto& target = table.method(callee);
            if (target.owner != table.method(caller).owner || target.parameters.empty() ||
                target.parameters.back() != owner || target.definition != types::Definition{def.image, next.operand}) {
                return {};
            }
            auto [item, fresh] = summaries.try_emplace(callee);
            if (fresh) {
                constexpr std::size_t max_summaries = 64;
                if (summaries.size() > max_summaries) return {};
                const auto parent = scope.image(def.image).tables().column(code[pos + 2].operand, 0);
                std::vector<std::uint32_t> indices;
                if (!parent || !summarize_argument(table, callee, count, parent, item->second, indices)) return {};
            }
            for (auto index : item->second.required) elements.push_back({next.il_offset, index, false});
            for (auto index : item->second.written) elements.push_back({next.il_offset, index, true});
            window.calls.push_back(next.il_offset);
            read = true;
            continue;
        }
        if (op != Code::Ldloca) return {};
        if (next.code == Code::Call) {
            const auto query = resolve(next, ir::ManagedOp::Call);
            if (!query || targets.count(next.il_offset) ||
                !scalar_span_query(table, owner, constructor, query)) {
                return {};
            }
            read = true;
            continue;
        }
        // No alias can intervene from taking the receiver's address up to
        // the terminal load/store. Typed IL verification still checks each
        // input and the projected method's body, including its throw arm.
        il::ElementAccess use{};
        if (!il::index_access(code, i, count, width, targets, use)) return {};
        const auto getter = resolve(code[i + 2], ir::ManagedOp::Call);
        if (!getter) return {};
        const auto& method = table.method(getter);
        const auto& result = table.type(method.result);
        if (method.owner != owner || method.definition.image != *core || !method.arguments.empty() ||
            method.parameters.size() != 1 || table.type(method.parameters[0]).element != 8 ||
            result.element != 0x10 || result.arguments.size() != 1 || result.arguments[0] != element ||
            (method.flags & 0x10)) {
            return {};
        }
        if (!indexed_reference(table, owner, method.definition)) return {};
        elements.push_back(use);
        window.indices.push_back(code[i + 2].il_offset);
    }
    if (!read && elements.empty()) return {};
    if (!body.init_locals && !elements.empty() && !il::definite_elements(code, elements)) return {};
    return window;
}

}  // namespace

StackWindow prove_stack_window(InstantiationTable& table, MethodId caller,
                               const std::vector<types::TypeId>& locals) {
    return metadata_window(table, caller, locals, [&](const il::Decoded& ins, ir::ManagedOp) {
        try {
            return table.bind_method(caller, ins.operand);
        } catch (Failure& failure) {
            const auto def = table.method(caller).definition;
            failure.il_offset = ins.il_offset;
            failure.image_index = def.image;
            failure.token = def.token;
            throw;
        }
    });
}

void project_stack_window(const StackWindow& proof, ir::CheckedMethod& method) {
    if (proof.indices.empty() && proof.calls.empty()) return;
    // An index result has exactly one terminal consumer. Every use shares
    // the same live descriptor and no instruction can replace its length.
    for (auto& site : method.sites) {
        if (std::binary_search(proof.calls.begin(), proof.calls.end(), site.il_offset)) {
            if (site.op != ir::ManagedOp::Call || site.binding.service || !site.count ||
                site.input_facts.size() != site.count || site.binding.parameters.size() != site.count ||
                site.binding.parameters.back().kind != ir::Kind::Value) {
                throw Failure{Error::Unsupported, "Unverified frame window transfer",
                              unknown_offset, site.il_offset};
            }
            site.input_facts.back() = {ir::FactKind::SpanLength, proof.count};
            continue;
        }
        if (!std::binary_search(proof.indices.begin(), proof.indices.end(), site.il_offset)) continue;
        if (site.op != ir::ManagedOp::Call || site.binding.service || site.count != 2 ||
            !(site.result == ir::ValueType{ir::Kind::ByRef, proof.element}) || !proof.count) {
            throw Failure{Error::Unsupported, "Unverified frame element access",
                          unknown_offset, site.il_offset};
        }
        site.input_facts = {{ir::FactKind::SpanLength, proof.count},
                            {ir::FactKind::BelowUnsigned, proof.count}};
    }
}

void project_span_argument(const InstantiationTable& table, MethodId method,
                           ir::CheckedMethod& checked, const std::vector<ir::Fact>& inputs) {
    if (inputs.empty() || inputs.back().kind != ir::FactKind::SpanLength ||
        !inputs.back().bits || table.method(method).parameters.size() != inputs.size()) return;
    StackWindow argument;
    argument.count = inputs.back().bits;
    il::ElementSummary summary;
    if (!summarize_argument(table, method, argument.count, 0, summary, argument.indices)) return;
    const auto owner = table.method(method).parameters.back();
    argument.element = table.type(owner).arguments.front();
    for (const auto& site : checked.sites) {
        if (!std::binary_search(argument.indices.begin(), argument.indices.end(), site.il_offset)) continue;
        if (site.op != ir::ManagedOp::Call || !site.binding.symbol ||
            table.method(site.binding.symbol).owner != owner ||
            !indexed_reference(table, owner, table.method(site.binding.symbol).definition)) return;
    }
    project_stack_window(argument, checked);
}

bool valid_stack_window(const InstantiationTable& table, MethodId caller,
                        const ir::CheckedMethod& checked, const ir::ManagedSite& allocation) {
    const auto def = table.method(caller).definition;
    if (checked.init_locals != table.scope().image(def.image).body(def.token).init_locals ||
        !checked.regions.empty() || allocation.op != ir::ManagedOp::LocalAlloc ||
        allocation.count != 1 || allocation.result.kind != ir::Kind::ByRef || !allocation.result.type ||
        allocation.result.readonly_byref || allocation.binding.service) {
        return false;
    }
    std::vector<types::TypeId> locals;
    for (const auto& local : checked.locals) {
        locals.push_back(local.kind == ir::Kind::Value ? local.type : 0);
    }
    std::map<std::uint32_t, const ir::ManagedSite*> sites;
    for (const auto& site : checked.sites) {
        if (!sites.emplace(site.il_offset, &site).second) {
            return false;
        }
    }
    const auto proof = metadata_window(table, caller, locals, [&](const il::Decoded& ins, ir::ManagedOp op) {
        const auto it = sites.find(ins.il_offset);
        if (it == sites.end() || it->second->op != op || it->second->binding.service) {
            return MethodId{};
        }
        const auto& binding = it->second->binding;
        if (!binding.symbol || binding.transfer != ir::CallTransfer::Normal ||
            binding.host_callback || binding.delegate || binding.constrained_type ||
            binding.constructor != (op == ir::ManagedOp::NewObject)) {
            return MethodId{};
        }
        const auto& target = table.method(binding.symbol);
        if (op == ir::ManagedOp::Call && (target.flags & 0x10)) {
            const auto result = table.type(target.result).element == 1 ? ir::Kind::Void : ir::Kind::I32;
            if (binding.owner.kind != ir::Kind::Void || binding.parameters.empty() ||
                binding.parameters.size() != target.parameters.size() ||
                it->second->count != target.parameters.size() ||
                binding.value.kind != result || it->second->result.kind != result ||
                !(binding.parameters.back() == ir::ValueType{ir::Kind::Value, target.parameters.back()})) {
                return MethodId{};
            }
            for (std::size_t i = 0; i + 1 < binding.parameters.size(); ++i) {
                if (binding.parameters[i].kind != ir::Kind::I32) return MethodId{};
            }
            return binding.symbol;
        }
        const auto owner = ir::ValueType{ir::Kind::Value, target.owner};
        if (!(binding.owner == owner)) return MethodId{};
        const auto declaring = table.type(target.owner).definition;
        if ((ins.operand >> 24) == 0x0a) {
            if (declaring.image != target.definition.image ||
                table.scope().find_declaration(def.image, ins.operand, declaring, false) != target.definition.token) {
                return MethodId{};
            }
        } else if (target.definition != types::Definition{def.image, ins.operand}) {
            return MethodId{};
        }
        if (op == ir::ManagedOp::Call) {
            if (binding.value.kind == ir::Kind::ByRef) {
                if (it->second->count != 2 || binding.parameters.size() != 1 ||
                    binding.parameters[0].kind != ir::Kind::I32 ||
                    !(binding.value == allocation.result) ||
                    !(it->second->result == allocation.result)) return MethodId{};
            } else if (it->second->count != 1 || !binding.parameters.empty() ||
                       it->second->result.kind != ir::Kind::I32 ||
                       binding.value.kind != ir::Kind::I32) {
                return MethodId{};
            }
        }
        if (op == ir::ManagedOp::NewObject && (it->second->count != 2 ||
            !(it->second->result == owner) || binding.parameters.size() != 2 ||
            !(binding.parameters[0] == allocation.result) || binding.parameters[1].kind != ir::Kind::I32)) {
            return MethodId{};
        }
        return binding.symbol;
    });
    for (auto call : proof.calls) {
        const auto& site = *sites.at(call);
        if (site.input_facts.empty() || site.input_facts.size() != site.count ||
            !(site.input_facts.back() == ir::Fact{ir::FactKind::SpanLength, proof.count})) return false;
    }
    for (auto index : proof.indices) {
        const auto& facts = sites.at(index)->input_facts;
        if (facts.size() != 2 || !(facts[0] == ir::Fact{ir::FactKind::SpanLength, proof.count}) ||
            !(facts[1] == ir::Fact{ir::FactKind::BelowUnsigned, proof.count})) return false;
    }
    return proof.offset == allocation.il_offset && proof.element == allocation.result.type;
}

ir::ValueType stack_span_allocation(InstantiationTable& table, MethodId caller, std::uint32_t offset) {
    const auto ctor = prove(table, caller, offset);
    if (!ctor) {
        return {};
    }
    return {ir::Kind::ByRef, table.type(table.method(ctor).owner).arguments[0]};
}

bool stack_span_call(InstantiationTable& table, MethodId caller, MethodId target, std::uint32_t offset) {
    // All authenticated pairs have a two-byte localloc and five-byte
    // constant length between the allocation offset and the constructor.
    return offset >= 7 && target && prove(table, caller, offset - 7) == target;
}

bool is_stack_span_site(const InstantiationTable& table, MethodId caller, std::uint32_t offset,
                        std::uint8_t element) {
    return element == (table.method(caller).definition.token == read_string ? 5 : 3) &&
           site(table, caller, offset);
}

}  // namespace novaclr::bcl::net10
