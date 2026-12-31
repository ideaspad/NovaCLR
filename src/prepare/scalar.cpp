#include "scalar.h"

#include "base/kernel.h"
#include "il/verify.h"
#include "metadata/cli_image.h"

namespace novaclr::prepare {

ir::CheckedMethod verify_scalar(const metadata::CliImage& image, std::uint32_t token) {
    try {
        // The metadata boundary rules out initializers, EH, and non-i32
        // signatures before passing a scalar stack model to the verifier.
        const metadata::ScalarBody body = image.scalar_body(token);
        return il::verify({body.il, body.argument_count, body.local_count,
                           body.max_stack, body.init_locals});
    } catch (Failure& failure) {
        if (failure.token == 0) {
            failure.token = token;
        }
        throw;
    }
}

}  // namespace novaclr::prepare
