#include "instances.h"

#include <algorithm>
#include <tuple>

namespace novaclr::vm::semantics {

namespace {

auto key(const Instance& instance) {
    const auto& def = instance.definition;
    return std::tie(def.declaring_type, def.method, def.type_arity, def.method_arity,
                    def.signature, def.constraints, def.eh_and_roots,
                    instance.type_arguments, instance.method_arguments,
                    instance.sharing, instance.dictionary);
}

bool is_closed(const std::vector<Identity>& arguments, std::uint32_t arity) {
    return arguments.size() == arity &&
           std::find(arguments.begin(), arguments.end(), 0) == arguments.end();
}

}  // namespace

bool Instance::operator<(const Instance& other) const {
    return key(*this) < key(other);
}

const Instance* InstanceTable::intern(const Instance& candidate) {
    const auto& def = candidate.definition;
    if (!def.declaring_type || !def.method || !def.signature || !def.constraints ||
        !def.eh_and_roots || !is_closed(candidate.type_arguments, def.type_arity) ||
        !is_closed(candidate.method_arguments, def.method_arity)) {
        return nullptr;
    }
    if (candidate.dictionary == 0 ? candidate.sharing != Sharing::Dedicated
                                  : candidate.sharing != Sharing::Dictionary) {
        return nullptr;
    }
    return &*instances_.insert(candidate).first;
}

}  // namespace novaclr::vm::semantics
