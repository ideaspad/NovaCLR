#ifndef NOVACLR_VM_SEMANTICS_INSTANCES_H
#define NOVACLR_VM_SEMANTICS_INSTANCES_H

#include <cstddef>
#include <cstdint>
#include <set>
#include <vector>

namespace novaclr::vm::semantics {

// Nonzero identities interned by the owning VM. Definitions include their
// module, types include layout, and the signature includes modreq/modopt and
// the return convention. None of these IDs can be reused across contexts.
using Identity = std::uint64_t;

struct GenericDefinition {
    Identity declaring_type;
    Identity method;
    std::uint32_t type_arity;
    std::uint32_t method_arity;
    Identity signature;
    Identity constraints;
    Identity eh_and_roots;
};

enum class Sharing { Dedicated, Dictionary };

struct Instance {
    GenericDefinition definition;
    std::vector<Identity> type_arguments;
    std::vector<Identity> method_arguments;
    Sharing sharing;
    Identity dictionary;

    bool operator<(const Instance& other) const;
};

class InstanceTable final {
public:
    InstanceTable() = default;
    InstanceTable(const InstanceTable&) = delete;
    InstanceTable& operator=(const InstanceTable&) = delete;

    // Only pass resolved, constraint-checked arguments. The returned descriptor
    // is stable until context teardown. nullptr means no instance was published.
    const Instance* intern(const Instance& candidate);
    std::size_t size() const { return instances_.size(); }

private:
    std::set<Instance> instances_;
};

}  // namespace novaclr::vm::semantics
#endif
