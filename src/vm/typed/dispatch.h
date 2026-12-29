#ifndef NOVACLR_VM_TYPED_DISPATCH_H
#define NOVACLR_VM_TYPED_DISPATCH_H

#include <cstdint>
#include <map>
#include <vector>

namespace novaclr::metadata {
struct ClosedMethodSpec;
struct TypeNode;
}
namespace novaclr::metadata::generic_detail { struct LinkedModules; }

namespace novaclr::vm::typed {

struct Module;
struct Function;
struct Instruction;
struct Call;
struct Plan;
struct Type;
struct ClosedMethod;

// Neither sentinel can be a MethodDef. An unresolved default interface
// slot faults only when invoked on the affected receiver.
constexpr uint32_t ambiguous_target = 0;
constexpr uint32_t missing_target = 0xffffffffu;
inline const char* dispatch_fault(uint32_t target) noexcept {
    if (target == ambiguous_target) {
        return "System.Runtime.AmbiguousImplementationException";
    }
    if (target == missing_target) {
        return "System.EntryPointNotFoundException";
    }
    return nullptr;
}

// A local virtual MethodDef or closed generic interface MemberRef maps
// concrete TypeDef tokens to local methods or receiver-specific faults. An
// abstract declaration need not have any concrete receiver in this module.
// Throws metadata::ParseError for malformed metadata and unsupported shapes.
std::map<uint32_t, uint32_t> virtual_targets(const Module& module, uint32_t method);

// The selected default may share a MethodDef with another construction.
// Its exact declaring arguments are indexed by concrete receiver.
std::map<uint32_t, uint32_t> closed_virtual_targets(const Module& module, uint32_t member,
                                                    std::map<uint32_t, std::vector<Type>>& scopes);
std::map<uint32_t, uint32_t> closed_virtual_targets(const Module& module, const metadata::ClosedMethodSpec& slot,
                                                    std::map<uint32_t, std::vector<Type>>& scopes);
bool valid_closed_dispatch(const Module& module, const Plan& plan, uint32_t member, uint32_t receiver);
bool valid_closed_dispatch(const Module& module, const Plan& plan, const Function& caller,
                           const Instruction& ins, const Call& call, uint32_t receiver, bool interface_self);
bool interface_implies(const Module& module, uint32_t caller_owner, const std::vector<Type>& caller_args,
                       uint32_t target_owner, const std::vector<Type>& target_args);

// Generic interface declarations and overrides may live in different
// assemblies. Neither a TypeDef nor a MethodDef RID alone identifies one.
struct ImportedDefaultFace {
    const Module& source;
    uint32_t definition;
    const metadata::TypeNode& type;
};

struct ImportedDefaultBody {
    const Module* source;
    uint32_t method;
};

ImportedDefaultBody imported_default_target(const metadata::generic_detail::LinkedModules& links,
                                            const Module& module, uint32_t method,
                                            const std::vector<ImportedDefaultFace>& faces,
                                            const std::vector<Type>& arguments, std::vector<Type>& declaring);

// A resolved, non-generic abstract slot in another image. The binder
// verifies its identity and that its signature contains no relative tokens.
std::map<uint32_t, uint32_t> imported_interface_targets(const Module& source, uint32_t member,
                                                       const Module& origin, uint32_t declaration);
bool imported_interface_match(const Module& source, uint32_t face, uint32_t receiver);
uint32_t direct_interface_target(const Module& origin, uint32_t declaration, uint32_t receiver);

// Check the static receiver's closed contract (including abstract bases)
// and the exact concrete dispatch table in one hierarchy traversal.
bool valid_closed_dispatch(const Module& module, uint32_t member, uint32_t receiver,
                           const std::map<uint32_t, uint32_t>& targets);

// A constrained call passes the original address to struct methods, and
// boxes a copy when the returned MethodDef belongs to an interface.
// Conflicts return a dispatch_fault sentinel. Test the constraint token
// for presence of the prefix, since ambiguous_target is zero.
uint32_t constrained_target(const Module& module, uint32_t method, uint32_t type);

// A static slot can be a plain MethodDef, a constructed MemberRef or a
// MethodSpec. Its signature is needed even when dispatch has no winner.
ClosedMethod static_declaration(const Module& module, uint32_t token, const Function& caller);

// Resolve a local static virtual or abstract slot on a closed struct.
// Return the selected body's actual declaring arguments separately
// from the slot arguments. Static dispatch has no receiver on the stack.
uint32_t constrained_static_target(const Module& module, uint32_t method, uint32_t type,
                                   const Function& caller, std::vector<Type>& declaring_arguments);

// Concrete struct TypeDefs implementing this slot. Like virtual_targets,
// keep conflicting defaults as receiver-specific dispatch faults.
std::map<uint32_t, uint32_t> boxed_targets(const Module& module, uint32_t method);

}  // namespace novaclr::vm::typed

#endif
