#ifndef NOVACLR_RUNTIME_STATIC_BINDING_H
#define NOVACLR_RUNTIME_STATIC_BINDING_H

#include <cstdint>

namespace novaclr::types {
class InstantiationTable;
}

namespace novaclr::vm {
class StaticState;
}

namespace novaclr::runtime {

class CallProgram;

// Called only for a private, not-yet-sealed domain. Never runs user IL.
CallProgram bind_static(types::InstantiationTable& types, vm::StaticState& statics,
                        std::uint32_t package_id);

}  // namespace novaclr::runtime

#endif
