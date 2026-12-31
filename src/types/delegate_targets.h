#ifndef NOVACLR_TYPES_DELEGATE_TARGETS_H
#define NOVACLR_TYPES_DELEGATE_TARGETS_H

#include "instantiation.h"

#include <map>
#include <set>

namespace novaclr::types {

// Local to a single InstantiationTable. Contains no GC roots, method body
// versions or host addresses. A collected instance may leave its ID here.
using DelegateTargets = std::map<TypeId, std::set<MethodId>>;

}  // namespace novaclr::types

#endif
