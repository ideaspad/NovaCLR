#include "il/verify.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using novaclr::Error;
using novaclr::Failure;
using novaclr::ir::Op;
using CodeBytes = std::vector<std::uint8_t>;

void check(bool condition, const char* reason) {
    if (!condition) {
        std::fprintf(stderr, "verify test: %s\n", reason);
        std::exit(1);
    }
}

novaclr::ir::CheckedMethod lower(const CodeBytes& code, std::uint32_t args = 1,
                                std::uint32_t locals = 0, bool init = false,
                                std::uint32_t max_stack = 8) {
    return novaclr::il::verify({{code.data(), static_cast<std::uint32_t>(code.size())},
                                args, locals, max_stack, init});
}

void reject(const CodeBytes& code, Error error, std::uint32_t offset,
            std::uint32_t locals = 0, std::uint32_t max_stack = 8) {
    try {
        lower(code, 1, locals, false, max_stack);
    } catch (const Failure& failure) {
        check(failure.code == error && failure.il_offset == offset, failure.reason);
        return;
    }
    check(false, "expected preparation failure");
}

void test_method_positions() {
    // KernelCases.Clamp, docs/evidence/kernel-contracts.md section 6.
    CodeBytes clamp{2, 0x16, 0x32, 10, 2, 0x1f, 10, 0x30, 2, 2, 0x2a, 0x1f, 10, 0x2a, 0x16, 0x2a};
    const auto result = lower(clamp);
    check(result.blocks.size() == 5 && result.instructions.size() == 12, "Clamp CFG");
    const auto& branch = result.instructions[2];
    check(branch.op == Op::Blt && branch.x == 1 && branch.y == 2 && branch.z == 10 &&
          result.instructions[branch.z].il_offset == 14, "signed branch target");
    clamp[3] = 2;
    reject(clamp, Error::BadImage, 2); // Into the operand at IL_0006.
    clamp[3] = 3;
    reject(clamp, Error::BadImage, 7); // Into the second comparison with no operands.

    const auto skip = lower({0x2b, 1, 0, 0x15, 0x2a});
    check(skip.instructions.size() == 3 && skip.instructions[0].z == 1 &&
          skip.instructions[1].il_offset == 3 && skip.instructions[1].y == UINT32_MAX,
          "dead block compaction and negative immediate");
    const auto loop = lower({0x2b, 0xfe});
    check(loop.instructions.size() == 1 && loop.instructions[0].z == 0, "closed loop");
}

void test_stack_and_locals() {
    // Enter the merge from a short path that sets V_0 and a longer path that does not.
    const CodeBytes diamond{2, 0x2d, 2, 0x2b, 4, 0x17, 0x0a, 0x2b, 4,
                            0x2b, 0, 0x2b, 0, 6, 0x2a};
    reject(diamond, Error::Unsupported, 13, 1);
    check(lower(diamond, 1, 1, true).init_locals, "entry initialization");
    const auto loop = lower({0x17, 0x0a, 6, 0x17, 0x59, 0x25, 0x0a, 0x2d, 0xf9, 6, 0x2a}, 0, 1);
    check(loop.slot_count == 3 && loop.blocks.size() == 3 &&
          loop.instructions[7].z == 2, "loop-carried assignment");

    // A stack snapshot must survive a later starg.s to its source.
    const auto copy = lower({2, 0x1f, 9, 0x10, 0, 0x2a});
    check(copy.instructions[0].x == 1 && copy.instructions[0].y == 0 &&
          copy.instructions[2].x == 0 && copy.instructions[2].y == 2 &&
          copy.instructions.back().x == 1, "argument aliases evaluation stack");
    const auto wide = lower({0x17, 0x13, 64, 0x11, 64, 0x2a}, 1, 65);
    check(wide.instructions[1].x == 65 && wide.slot_count == 67, "second assignment word");
    reject({0x17, 0x13, 64, 6, 0x2a}, Error::Unsupported, 3, 65);
    reject({3, 0x2a}, Error::BadImage, 0);
    reject({0x17, 0x0a, 2, 0x2a}, Error::BadImage, 1);
    reject({0x17, 0x25, 0x58, 0x2a}, Error::BadImage, 1, 0, 1);
    reject({0x17, 0x2b, 0xfd}, Error::BadImage, 0); // Nonempty stack on entry backedge.
    reject({0x2a}, Error::BadImage, 0);
    reject({0x16, 0x17, 0x2a}, Error::BadImage, 2);
    reject({0x16}, Error::BadImage, 0);
    reject({0x14, 0x2a}, Error::Unsupported, 0);
}

void test_bit_semantics() {
    const auto result = lower({0x15, 0x17, 0xfe, 0x03, 0x17, 0x64, 0x2a}, 0);
    check(result.instructions[2].op == Op::CgtUn && result.instructions[2].x == 0 &&
          result.instructions[2].y == 0 && result.instructions[2].z == 1 &&
          result.instructions[4].op == Op::ShrUn, "unsigned operations");
}

struct Binder {
    std::uint32_t requests = 0;

    static novaclr::il::Binding bind(void* context, Op op, std::uint32_t token, std::uint32_t) {
        ++static_cast<Binder*>(context)->requests;
        if (op == Op::Call && token == 0x06000001) {
            return {70000, 2, true};
        }
        if (op == Op::Call && token == 0x06000002) {
            return {23, 0, false};
        }
        if ((op == Op::LoadStatic || op == Op::StoreStatic) && token == 0x04000001) {
            return {17};
        }
        throw Failure{Error::ResolutionFailed, "Unknown test binding"};
    }

    novaclr::ir::CheckedMethod verify_void(const CodeBytes& code) {
        return novaclr::il::verify({{code.data(), static_cast<std::uint32_t>(code.size())},
                                    0, 1, 2, false, false, this, bind});
    }

    void invalid(const CodeBytes& code, Error error, std::uint32_t offset) {
        try {
            verify_void(code);
        } catch (const Failure& failure) {
            check(failure.code == error && failure.il_offset == offset, failure.reason);
            return;
        }
        check(false, "invalid static method accepted");
    }
};

void test_static_binding() {
    Binder binder;
    // Static initializer shape: F = Add(F, 1), then return without a value.
    const auto init = binder.verify_void({0x7e, 1, 0, 0, 4, 0x17, 0x28, 1, 0, 0, 6,
                                          0x80, 1, 0, 0, 4, 0x2a});
    const auto& body = init.instructions;
    check(!init.returns_value && init.slot_count == 3 && body.size() == 5 &&
          body[0].op == Op::LoadStatic && body[0].x == 1 && body[0].y == 17 &&
          body[2].op == Op::Call && body[2].x == 1 && body[2].y == 70000 && body[2].z == 2 &&
          body[3].op == Op::StoreStatic && body[3].x == 1 && body[3].y == 17 &&
          body[4].op == Op::RetVoid && binder.requests == 3, "static initializer shape");

    // Skip an unresolved call, then pass no slots and receive no result.
    const auto empty = binder.verify_void({0x2b, 5, 0x28, 3, 0, 0, 6, 0x28, 2, 0, 0, 6, 0x2a});
    check(empty.instructions.size() == 3 && empty.instructions[1].x == empty.slot_count &&
          empty.instructions[1].z == 0 && binder.requests == 4, "dead edge triggered binding");

    // Incoming assignments shrink at the last block. Its symbol must stay stable.
    binder.verify_void({0x16, 0x2d, 2, 0x2b, 4, 0x17, 0x0a, 0x2b, 4, 0x2b, 0, 0x2b, 0,
                        0x28, 2, 0, 0, 6, 0x2a});
    check(binder.requests == 5, "repeated symbol resolution at dataflow merge");
    binder.invalid({0x17, 0x2a}, Error::BadImage, 1);
    binder.invalid({0x17, 0x28, 1, 0, 0, 6, 0x2a}, Error::BadImage, 1);
    binder.invalid({0, 0x28, 3, 0, 0, 6, 0x2a}, Error::ResolutionFailed, 1);
    reject({0x28, 1, 0, 0, 6, 0x2a}, Error::Unsupported, 0);
}

}  // namespace

int main() {
    try {
        test_method_positions();
        test_stack_and_locals();
        test_bit_semantics();
        test_static_binding();
        std::puts("Checked i32 IR OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Unexpected IL %u: %s\n", failure.il_offset, failure.reason);
        return 1;
    }
}
