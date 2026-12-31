#include "managed_calli.h"

#include "il/decode.h"
#include "types/assignability.h"
#include "types/signature_modifiers.h"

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

void validate_operand(InstantiationTable& table, types::TypeId id, Index token) {
    // Follow structural wrappers without walking arbitrary nominal fields.
    // Never represent a typed pointer argument as a native integer.
    for (;;) {
        const auto& type = table.type(id);
        if (type.element == 0x0f || type.element == 0x16 || type.element == 0x1b) {
            reject(Error::Unsupported, "Native or nested function pointer in indirect signature", token);
        }
        if (type.element != 0x10 && type.element != 0x1d) return;
        id = type.arguments.front();
    }
}

void match(InstantiationTable& table, const types::IndirectSignature& signature,
           MethodId target, Index token) {
    if (!target) {
        reject(Error::BadImage, "Missing managed function identity", token);
    }
    const auto& method = table.method(target);
    const auto declaration = method.definition;
    const auto info = table.scope().image(declaration.image).method(declaration.token);
    if (!(info.flags & 0x10) || (info.flags & 0x2400) || !info.rva || (info.impl_flags & 0x1007) ||
        info.name == ".ctor" || info.name == ".cctor") {
        reject(Error::Unsupported, "Expected a static managed IL target", token);
    }
    // The currently supported standalone/local signatures are unmodified.
    // A closed BYREF TypeId alone does not identify its source modifiers.
    if (types::has_modifiers(table.scope(), declaration)) {
        reject(Error::Unsupported, "Modified indirect target signature", token);
    }
    if (method.result != signature.result || method.parameters != signature.parameters) {
        reject(Error::BadImage, "Indirect signature differs from the closed method", token);
    }
    if (!types::core_method_attributes(table, target, "System.Runtime.InteropServices",
                                       "UnmanagedCallersOnlyAttribute").empty()) {
        reject(Error::Unsupported, "Managed call to an unmanaged-only target", token);
    }
    validate_operand(table, signature.result, token);
    for (const auto parameter : signature.parameters) {
        validate_operand(table, parameter, token);
    }
    types::validate_method_constraints(table, target);
}

}  // namespace

void validate_managed_calli(InstantiationTable& table, MethodId caller,
                            Index signature_token, MethodId target) {
    match(table, table.indirect_signature(caller, signature_token), target, signature_token);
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
