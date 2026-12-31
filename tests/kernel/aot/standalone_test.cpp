#include "emit.h"

#include "base/kernel.h"

#include <cstdio>

namespace {

using namespace novaclr;

bool rejects(ir::Op op) {
    ir::CheckedMethod method{};
    method.slot_count = 2;
    method.returns_value = op != ir::Op::RetVoid;
    method.instructions.push_back({ir::Op::ConstI32, 0, 0, 0, 0});
    method.instructions.push_back({op, 0, method.returns_value ? 1u : 0u, 0, 1});
    if (method.returns_value) {
        method.instructions.push_back({ir::Op::Ret, 0, 0, 0, 6});
    }
    try {
        (void)aot::emit_cpp(method, 1);
    } catch (const Failure& failure) {
        return failure.code == Error::Unsupported && failure.il_offset == 1;
    }
    return false;
}

}  // namespace

int main() {
    using novaclr::ir::Op;
    for (const auto op : {Op::Call, Op::LoadStatic, Op::StoreStatic, Op::RetVoid}) {
        if (!rejects(op)) {
            std::fputs("Standalone entry accepted an incompatible VM transfer\n", stderr);
            return 1;
        }
    }
    return 0;
}
