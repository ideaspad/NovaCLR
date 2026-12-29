#ifndef NOVACLR_INTERP_INTRINSIC_H
#define NOVACLR_INTERP_INTRINSIC_H

#include "bcl/net10/integer.h"

namespace novaclr::ir {

inline const char* run_intrinsic(uint32_t id, const int32_t* args, int32_t& output) noexcept {
    return bcl::integer_call(static_cast<bcl::IntegerOp>(id), args, output);
}

}  // namespace novaclr::ir

#endif
