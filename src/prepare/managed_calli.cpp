#include "managed_calli.h"

#include "il/decode.h"
#include "types/assignability.h"
#include "types/signature_modifiers.h"

#include <set>
#include <utility>

namespace novaclr::prepare {
namespace {

using Index = std::uint32_t;
using il::Code;
using types::InstantiationTable;
using types::MethodId;

[[noreturn]] void reject(Error code, const char* reason, Index token, Index offset = unknown_offset) {
    throw Failure{code, reason, unknown_offset, offset, token};
}

void validate_operand(const InstantiationTable& table, types::TypeId id, Index token) {
    // Follow structural wrappers without walking arbitrary nominal fields.
    // Never represent a typed pointer or stack-only argument frame type in calli.
    const auto core = table.scope().core_library();
    for (;;) {
        const auto& type = table.type(id);
        if (type.element == 0x0f || type.element == 0x16) {
            reject(Error::Unsupported, "Native or typed reference in indirect signature", token);
        }
        if (core && !type.element && type.definition.image == *core && type.definition.token) {
            const auto& scope = table.scope();
            if (type.definition == scope.find_type(*core, "System", "RuntimeArgumentHandle") ||
                type.definition == scope.find_type(*core, "System", "ArgIterator")) {
                reject(Error::Unsupported, "Escaping stack-only argument in indirect signature", token);
            }
        }
        if (type.element == 0x1b) {
            for (const auto part : type.arguments) {
                validate_operand(table, part, token);
            }
            return;
        }
        if (type.element != 0x10 && type.element != 0x1d) return;
        id = type.arguments.front();
    }
}

std::optional<Index> producer_ldftn_token(const InstantiationTable& table, MethodId method);

void check_target_declaration(const InstantiationTable& table, MethodId target, Index token) {
    if (!target) {
        reject(Error::BadImage, "Missing managed function identity", token);
    }
    const auto& method = table.method(target);
    const auto declaration = method.definition;
    const auto info = table.scope().image(declaration.image).method(declaration.token);
    if (!(info.flags & 0x10) || (info.flags & 0x2400) || !info.rva || (info.impl_flags & 0x1007) ||
        method.vararg || info.name == ".ctor" || info.name == ".cctor") {
        reject(Error::Unsupported, "Expected a static managed IL target", token);
    }
    if (is_function_producer_candidate(table, target)) {
        reject(Error::Unsupported, "Function producer cannot be used as an indirect target", token);
    }
    if (table.scope().core_library().has_value() && types::is_finalizer_method(table, target)) {
        reject(Error::Unsupported, "Finalizer method cannot be bound as a static function pointer", token);
    }
    // The currently supported standalone/local signatures are unmodified.
    // A closed BYREF TypeId alone does not identify its source modifiers.
    if (types::has_modifiers(table.scope(), declaration)) {
        reject(Error::Unsupported, "Modified indirect target signature", token);
    }
    if (!types::core_method_attributes(table, target, "System.Runtime.InteropServices",
                                       "UnmanagedCallersOnlyAttribute").empty()) {
        reject(Error::Unsupported, "Managed call to an unmanaged-only target", token);
    }
    validate_operand(table, method.result, token);
    for (const auto parameter : method.parameters) {
        validate_operand(table, parameter, token);
    }
}

types::TypeId check_target(InstantiationTable& table, MethodId target, Index token) {
    check_target_declaration(table, target, token);
    types::validate_method_constraints(table, target);
    const auto& method = table.method(target);
    return table.function_pointer(method.result, method.parameters);
}

void match(InstantiationTable& table, const types::IndirectSignature& signature,
           MethodId target, Index token) {
    validate_operand(table, signature.result, token);
    for (const auto parameter : signature.parameters) {
        validate_operand(table, parameter, token);
    }
    const auto target_type = check_target(table, target, token);
    const auto sig_type = table.function_pointer(signature.result, signature.parameters);
    if (target_type != sig_type) {
        reject(Error::BadImage, "Indirect signature differs from the closed method", token);
    }
}

}  // namespace

types::TypeId validate_managed_function_target(InstantiationTable& table, MethodId target,
                                               Index token) {
    return check_target(table, target, token);
}

types::TypeId validate_managed_calli_signature(InstantiationTable& table, MethodId caller,
                                               Index signature_token) {
    const auto sig = table.indirect_signature_type(caller, signature_token);
    validate_operand(table, sig, signature_token);
    return sig;
}

void validate_managed_calli(InstantiationTable& table, MethodId caller,
                            Index signature_token, MethodId target) {
    const auto sig_type = validate_managed_calli_signature(table, caller, signature_token);
    const auto target_type = check_target(table, target, signature_token);
    if (target_type != sig_type) {
        reject(Error::BadImage, "Indirect signature differs from the closed method", signature_token);
    }
}

namespace {

bool has_producer_access(const InstantiationTable& table, types::TypeId caller_owner,
                         types::TypeId target_owner, Index flags) {
    const auto& scope = table.scope();
    const auto caller = table.type(caller_owner).definition;
    auto owner = table.type(target_owner).definition;
    if (!caller.token || !owner.token) {
        return false;
    }
    const bool same_image = caller.image == owner.image;
    std::set<Index> enclosing;
    if (same_image) {
        for (auto current = caller; current.token; current.token = scope.enclosing(current)) {
            enclosing.insert(current.token);
        }
    }
    const Index access = flags & 7u;
    const bool granted = access == 6u ||
        (same_image && (access == 3u || access == 5u)) ||
        (access == 1u && enclosing.count(owner.token) != 0);
    if (!granted) {
        return false;
    }
    const auto& tables = scope.image(owner.image).tables();
    while (owner.token) {
        const auto visibility = tables.column(owner.token, 0) & 7u;
        const auto parent = scope.enclosing(owner);
        const bool visible = visibility == 1u || visibility == 2u ||
            (same_image && (visibility == 0u || visibility == 5u || visibility == 7u)) ||
            (visibility == 3u && enclosing.count(parent) != 0);
        if (!visible) {
            return false;
        }
        owner.token = parent;
    }
    return true;
}

std::optional<Index> producer_ldftn_token(const InstantiationTable& table, MethodId method) {
    if (!method) {
        return std::nullopt;
    }
    const auto& producer = table.method(method);
    if (!producer.arguments.empty() || !table.type(producer.owner).arguments.empty()) {
        return std::nullopt;
    }
    const auto source = producer.definition;
    const auto& scope = table.scope();
    const auto& image = scope.image(source.image);
    if (image.is_reference_assembly()) {
        return std::nullopt;
    }
    const auto info = image.method(source.token);
    if (!(info.flags & 0x10u) || (info.flags & 0x2400u) || !info.rva ||
        (info.impl_flags & 0x1007u) || producer.vararg || !producer.parameters.empty() ||
        info.name == ".ctor" || info.name == ".cctor" ||
        table.type(producer.result).element != 0x18u) {
        return std::nullopt;
    }
    const auto body = image.body(source.token);
    if (body.has_eh || !body.clauses.empty() || body.local_signature || !body.il.size) {
        return std::nullopt;
    }
    const auto code = il::decode(body.il);
    Index ldftn_token = 0;
    bool saw_ldftn = false;
    bool saw_ret = false;
    for (const auto& ins : code) {
        if (!ins.prefixes.empty()) {
            return std::nullopt;
        }
        if (ins.code == Code::Nop) {
            continue;
        }
        if (!saw_ldftn) {
            if (ins.code != Code::Ldftn) {
                return std::nullopt;
            }
            ldftn_token = ins.operand;
            saw_ldftn = true;
        } else if (!saw_ret) {
            if (ins.code != Code::Ret) {
                return std::nullopt;
            }
            saw_ret = true;
        } else {
            return std::nullopt;
        }
    }
    if (!saw_ldftn || !saw_ret) {
        return std::nullopt;
    }
    const Index tag = ldftn_token >> 24;
    if (tag == 0x0au) {
        const auto parent = image.tables().column(ldftn_token, 0);
        if ((parent & 7u) > 1u) {
            return std::nullopt;
        }
    } else if (tag != 0x06u) {
        return std::nullopt;
    }
    return ldftn_token;
}

}  // namespace

bool is_function_producer_candidate(const InstantiationTable& table, MethodId method) {
    try {
        return producer_ldftn_token(table, method).has_value();
    } catch (const Failure&) {
        return false;
    }
}

std::optional<FunctionProducer> proven_function_producer(InstantiationTable& table, MethodId method) {
    try {
        const auto ldftn_token = producer_ldftn_token(table, method);
        if (!ldftn_token) {
            return std::nullopt;
        }
        const auto& producer = table.method(method);
        const auto target = table.bind_method(method, *ldftn_token);
        const auto& target_info = table.method(target);
        if (!target_info.arguments.empty() || !table.type(target_info.owner).arguments.empty() ||
            table.scope().image(target_info.definition.image).is_reference_assembly() ||
            !has_producer_access(table, producer.owner, target_info.owner, target_info.flags)) {
            return std::nullopt;
        }
        const auto sig = check_target(table, target, *ldftn_token);
        return FunctionProducer{target, sig};
    } catch (const Failure&) {
        return std::nullopt;
    }
}

bool valid_function_producer(const InstantiationTable& table, MethodId method,
                             MethodId target, types::TypeId signature) {
    try {
        if (!target || !signature) {
            return false;
        }
        const auto ldftn_token = producer_ldftn_token(table, method);
        if (!ldftn_token) {
            return false;
        }
        const auto& producer = table.method(method);
        const auto& target_info = table.method(target);
        if (!target_info.arguments.empty() || !table.type(target_info.owner).arguments.empty()) {
            return false;
        }
        const auto& scope = table.scope();
        if (scope.method(producer.definition.image, *ldftn_token) != target_info.definition) {
            return false;
        }
        if (scope.image(target_info.definition.image).is_reference_assembly() ||
            !has_producer_access(table, producer.owner, target_info.owner, target_info.flags)) {
            return false;
        }
        check_target_declaration(table, target, *ldftn_token);
        const auto& sig = table.type(signature);
        if (sig.element != 0x1bu || sig.arguments.size() != 1u + target_info.parameters.size() ||
            sig.arguments[0] != target_info.result) {
            return false;
        }
        for (std::size_t i = 0; i < target_info.parameters.size(); ++i) {
            if (sig.arguments[1u + i] != target_info.parameters[i]) {
                return false;
            }
        }
        return true;
    } catch (const Failure&) {
        return false;
    }
}

FunctionSites managed_function_sites(InstantiationTable& table, MethodId caller) {
    FunctionSites result;
    result.table_ = &table;
    result.caller_ = caller;
    std::map<Index, types::IndirectSignature> declared;
    result.locals = table.locals(caller, declared);
    if (!declared.empty()) {
        result.scan(table, caller, declared);
    }
    return result;
}

void FunctionSites::scan(InstantiationTable& table, MethodId caller,
                         const std::map<Index, types::IndirectSignature>& declared) {
    const auto source = table.method(caller).definition;
    const auto body = table.scope().image(source.image).body(source.token);
    if (!body.clauses.empty()) {
        reject(Error::Unsupported, "Function provenance across exception regions", source.token);
    }
    const auto code = il::decode(body.il);
    functions.resize(locals.size());
    // A single straight-line definition chain is sufficient for C# function
    // temporaries. No join, handler or writable alias can change the proven
    // target. The stack verifier still checks the actual consuming operand.
    MethodId previous = 0;
    for (const auto& instruction : code) {
        const auto op = instruction.code;
        const auto token = instruction.operand;
        const auto offset = instruction.il_offset;
        if ((op >= Code::Br && op <= Code::Switch) || op == Code::Leave || op == Code::Jmp) {
            reject(Error::Unsupported, "Indirect call target needs control flow analysis", source.token, offset);
        }
        const auto producer = previous;
        previous = 0;
        if (op == Code::Ldftn) {
            previous = table.bind_method(caller, token);
        } else if (op == Code::Calli) {
            if (!instruction.prefixes.empty()) {
                reject(Error::Unsupported, "Prefixed indirect call", token, offset);
            }
            try {
                validate_managed_calli(table, caller, token, producer);
            } catch (Failure& failure) {
                failure.il_offset = offset;
                throw;
            }
            calls_.emplace(offset, std::make_pair(token, producer));
        } else if (op == Code::Ldloc || op == Code::Ldloca || op == Code::Stloc) {
            const auto found = declared.find(token);
            if (found == declared.end()) continue;
            auto& function = functions[token];
            if (op == Code::Ldloca) {
                reject(Error::Unsupported, "Address of a managed function local", body.local_signature, offset);
            }
            if (op == Code::Ldloc) {
                if (!function) {
                    reject(Error::BadImage, "Read before function assignment", body.local_signature, offset);
                }
                previous = function;
                continue;
            }
            if (function && function != producer) {
                reject(Error::Unsupported, "Managed function local has multiple targets", body.local_signature, offset);
            }
            try {
                match(table, found->second, producer, body.local_signature);
            } catch (Failure& failure) {
                failure.il_offset = offset;
                throw;
            }
            function = producer;
        }
    }
    for (const auto& entry : declared) {
        if (!functions[entry.first]) {
            reject(Error::Unsupported, "Function local lacks a closed target", body.local_signature);
        }
    }
}

MethodId FunctionSites::target(InstantiationTable& table, MethodId caller, Index token, Index offset) {
    if (&table != table_ || caller != caller_) {
        reject(Error::BadArgument, "Indirect site outside caller scope", token, offset);
    }
    if (calls_.empty() && functions.empty()) {
        scan(table, caller, {});
    }
    const auto found = calls_.find(offset);
    if (found == calls_.end() || found->second.first != token) {
        reject(Error::BadImage, "Unproven indirect call site", token, offset);
    }
    return found->second.second;
}

}  // namespace novaclr::prepare
