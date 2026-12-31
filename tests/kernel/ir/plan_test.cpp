#include "prepare/call_plan.h"

#include "il/decode.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <stdexcept>

namespace {
using namespace novaclr;

void check(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void write_u32(std::uint8_t* out, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        out[i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
}

std::vector<std::uint8_t> read_fixture(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = file.tellg();
    check(length > 0 && length <= UINT32_MAX, "invalid fixture length");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(bytes.data()), length);
    check(file.good(), "failed to read KernelCases.dll");
    return bytes;
}

void test_recursive_call(std::vector<std::uint8_t> bytes, const metadata::CliImage& original) {
    // Reuse a tiny body and its static int32(int32) signature. A call to
    // exactly the same instance is finite to prepare, even with no base case.
    const auto token = original.resolve_i32("Nova.Tests.KernelCases", "Clamp", "i32(i32)");
    const auto body = original.scalar_body(token);
    check(body.il.size >= 7, "fixture too small for recursive body");
    auto* il = bytes.data() + body.file_offset;
    std::fill_n(il, body.il.size, std::uint8_t{0});
    il[0] = 0x02; // ldarg.0
    il[1] = 0x28; // call MethodDef
    write_u32(il + 2, token);
    il[body.il.size - 1] = 0x2a; // ret
    const metadata::CliImage image({bytes.data(), static_cast<std::uint32_t>(bytes.size())});
    const types::BindingScope scope({&image});
    types::InstantiationTable table(scope);
    const auto entry = table.entry({0, token});
    const auto plan = prepare::plan_calls(table, entry, {1, 1});
    check(plan.methods.size() == 1 && plan.methods.front().checked.instructions.at(1).y == entry,
          "recursive target was not interned");
}

// P01: Mutual recursion A -> B -> A prepares finitely with exact boundaries,
// and a missing final dependency in B rejects at preparation with zero steps.
void test_mutual_recursion(const std::vector<std::uint8_t>& bytes, const metadata::CliImage& original) {
    const auto tok_a = original.resolve_i32("Nova.Tests.KernelCases", "Clamp", "i32(i32)");
    const auto tok_b = original.resolve_i32("Nova.Tests.KernelCases", "Statics", "i32(i32)");
    const auto body_a = original.scalar_body(tok_a);
    const auto body_b = original.scalar_body(tok_b);
    check(body_a.il.size >= 7 && body_b.il.size >= 14, "fixture too small for mutual recursion");

    // 1. Complete finite mutual recursion A -> B -> A.
    {
        auto complete = bytes;
        auto* il_a = complete.data() + body_a.file_offset;
        std::fill_n(il_a, body_a.il.size, std::uint8_t{0});
        il_a[0] = 0x02; // ldarg.0
        il_a[1] = 0x28; // call B
        write_u32(il_a + 2, tok_b);
        il_a[body_a.il.size - 1] = 0x2a;

        auto* il_b = complete.data() + body_b.file_offset;
        std::fill_n(il_b, body_b.il.size, std::uint8_t{0});
        il_b[0] = 0x02; // ldarg.0
        il_b[1] = 0x28; // call A
        write_u32(il_b + 2, tok_a);
        il_b[body_b.il.size - 1] = 0x2a;

        const metadata::CliImage image({complete.data(), static_cast<std::uint32_t>(complete.size())});
        const types::BindingScope scope({&image});
        types::InstantiationTable table(scope);
        const auto entry = table.entry({0, tok_a});
        const auto plan = prepare::plan_calls(table, entry, {2, 2});
        check(plan.methods.size() == 2, "mutual recursion prepared a duplicate body");
        std::uint32_t total_ins = 0;
        for (const auto& m : plan.methods) {
            total_ins += static_cast<std::uint32_t>(m.checked.instructions.size());
        }
        check(prepare::plan_calls(table, entry, {2, 2, total_ins}).methods.size() == 2,
              "exact instruction limit rejected mutual recursion");
        for (const auto tight : {prepare::PlanLimits{1, 2, total_ins},
                                 prepare::PlanLimits{2, 1, total_ins},
                                 prepare::PlanLimits{2, 2, total_ins - 1}}) {
            bool rejected = false;
            try {
                (void)prepare::plan_calls(table, entry, tight);
            } catch (const Failure& f) {
                rejected = f.code == Error::LimitExceeded && f.steps == 0;
            }
            check(rejected, "off-by-one mutual recursion limit did not fail cleanly");
        }
    }

    // 2. Mutual recursion A -> B -> A where B also has a missing dependency.
    {
        const auto interior = original.resolve_i32("Nova.Tests.KernelCases", "Interior", "i32(i32)");
        std::uint32_t missing_member = 0;
        for (const auto& ins : il::decode(original.body(interior).il)) {
            if (ins.code == il::Code::Call && (ins.operand >> 24) == 0x06u) {
                for (const auto& nested : il::decode(original.body(ins.operand).il)) {
                    if (nested.code == il::Code::Call && (nested.operand >> 24) == 0x0au) {
                        missing_member = nested.operand;
                        break;
                    }
                }
                if (missing_member) break;
            }
        }
        check(missing_member != 0, "missing external MemberRef in Interior");

        auto incomplete = bytes;
        auto* il_a = incomplete.data() + body_a.file_offset;
        std::fill_n(il_a, body_a.il.size, std::uint8_t{0});
        il_a[0] = 0x02;
        il_a[1] = 0x28;
        write_u32(il_a + 2, tok_b);
        il_a[body_a.il.size - 1] = 0x2a;

        auto* il_b = incomplete.data() + body_b.file_offset;
        std::fill_n(il_b, body_b.il.size, std::uint8_t{0});
        il_b[0] = 0x02;
        il_b[1] = 0x28; // call A
        write_u32(il_b + 2, tok_a);
        il_b[6] = 0x26; // pop
        il_b[7] = 0x28; // call missing external MemberRef
        write_u32(il_b + 8, missing_member);
        il_b[12] = 0x16; // ldc.i4.0
        il_b[body_b.il.size - 1] = 0x2a;

        const metadata::CliImage image({incomplete.data(), static_cast<std::uint32_t>(incomplete.size())});
        const types::BindingScope scope({&image});
        types::InstantiationTable table(scope);
        const auto entry = table.entry({0, tok_a});
        bool rejected = false;
        try {
            (void)prepare::plan_calls(table, entry);
        } catch (const Failure& f) {
            rejected = f.code == Error::ResolutionFailed && f.token == tok_b &&
                       f.image_index == 0 && f.il_offset == 7 && f.steps == 0;
        }
        check(rejected, "broken mutual recursion did not report B's missing callee");
        const auto wrap = table.entry({0, image.resolve_i32("Nova.Tests.KernelCases", "Wrap", "i32(i32)")});
        check(prepare::plan_calls(table, wrap, {1, 0}).methods.size() == 1,
              "broken mutual recursion polluted independent entry");
    }
}

void test(const char* path) {
    const auto bytes = read_fixture(path);
    const metadata::CliImage image({bytes.data(), static_cast<std::uint32_t>(bytes.size())});
    const types::BindingScope scope({&image});
    types::InstantiationTable table(scope);
    const auto method = [&](const char* name) {
        const auto token = image.resolve_i32("Nova.Tests.KernelCases", name, "i32(i32)");
        return table.entry({0, token});
    };
    const auto entry = method("Statics");
    const auto expect_rejection = [&](prepare::PlanLimits limits) {
        try {
            (void)prepare::plan_calls(table, entry, limits);
            check(false, "closure escaped its limit");
        } catch (const Failure& failure) {
            check(failure.code == Error::LimitExceeded && failure.token != 0 &&
                  failure.steps == 0, "bad closure limit diagnostic");
        }
    };
    expect_rejection({2});
    expect_rejection({3, 2});
    expect_rejection({3, 6});
    expect_rejection({3, 7, 1});

    // KernelCases.Statics contains three calls to two closed Bump instances.
    // Each instance loads and stores its own closed State<T>.Count.
    const auto plan = prepare::plan_calls(table, entry, {3, 7});
    check(plan.entry == entry && plan.methods.size() == 3 && plan.fields.size() == 2,
          "wrong closed plan size");
    std::uint32_t total_ins = 0;
    for (const auto& m : plan.methods) {
        total_ins += static_cast<std::uint32_t>(m.checked.instructions.size());
    }
    check(prepare::plan_calls(table, entry, {3, 7, total_ins}).methods.size() == 3,
          "exact instruction limit rejected valid closure");
    expect_rejection({3, 7, total_ins - 1});
    check(plan.types.size() == 4 && plan.types.front().module == 0, "module order");
    std::array<types::MethodId, 3> calls{};
    std::size_t count = 0;
    for (const auto& ins : plan.methods.front().checked.instructions) {
        if (ins.op == ir::Op::Call) {
            check(ins.z == 0, "Bump parameter count");
            calls.at(count++) = ins.y;
        }
    }
    check(count == 3 && calls[0] == calls[2] && calls[0] != calls[1], "wrong call identity");
    check(table.method(calls[0]).definition == table.method(calls[1]).definition,
          "generic method declaration changed");
    check(plan.fields[0].owner != plan.fields[1].owner &&
          table.field(plan.fields[0].id).definition == table.field(plan.fields[1].id).definition,
          "static storage not separated");
    for (std::size_t i = 1; i < plan.methods.size(); ++i) {
        const auto& callee = plan.methods[i];
        check(callee.checked.returns_value && callee.checked.argument_count == 0, "Bump signature");
        const auto argument = table.method(callee.id).arguments.at(0);
        std::uint32_t accesses = 0;
        for (const auto& ins : callee.checked.instructions) {
            if (ins.op == ir::Op::LoadStatic || ins.op == ir::Op::StoreStatic) {
                check(table.type(table.field(ins.y).owner).arguments.at(0) == argument,
                      "wrong substitution at field access");
                ++accesses;
            }
        }
        check(accesses == 2, "lost static access");
    }
    expect_rejection({2}); // Interning during a prior request cannot bypass a limit.
    const auto unwind = method("Unwind");
    try {
        (void)prepare::plan_calls(table, unwind);
        check(false, "EH method admitted");
    } catch (const Failure& failure) {
        check(failure.code == Error::Unsupported && failure.token == table.method(unwind).definition.token,
              "wrong EH failure");
    }
    const auto single = prepare::plan_calls(table, method("Clamp"), {1, 0});
    check(single.methods.size() == 1 && single.fields.empty(), "stale plan after rejection");
    test_recursive_call(bytes, image);
    test_mutual_recursion(bytes, image);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "expected KernelCases.dll");
        test(argv[1]);
        std::puts("static call plan OK");
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "VM failure at token %08x IL %08x: %s\n", failure.token,
                     failure.il_offset, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "test failed: %s\n", error.what());
    }
    return 1;
}
