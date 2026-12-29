#include "interp/execute.h"
#include "ir/program.h"
#include "metadata/image.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <vector>

namespace {

using namespace novaclr;
using ir::Op;
using ir::Optimization;
using Bytes = std::vector<uint8_t>;

constexpr uint32_t token = 0x06000001;
constexpr Optimization modes[] = {
    Optimization::None, Optimization::CopyPropagation, Optimization::RedundantConstants
};

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::fprintf(stderr, "TASK-015 IR line %d: %s\n", __LINE__, #condition); \
        std::exit(EXIT_FAILURE); \
    } \
} while (false)

metadata::Image make_image(const Bytes& il) {
    metadata::Image image;
    auto& method = image.methods.emplace_back();
    method.token = token;
    method.flags = 0x16;
    method.signature = "i32(i32)";
    method.supported = true;
    method.parameter_count = 1;
    method.max_stack = 2;
    image.bytes = {0xcc, 0xcc, 0xcc};  // Keep file offsets distinct from IL offsets.
    method.il_offset = image.bytes.size();
    method.il_size = il.size();
    image.bytes.insert(image.bytes.end(), il.begin(), il.end());
    return image;
}

void reject(const Bytes& il, uint32_t offset, int32_t status = 3) {
    const auto image = make_image(il);
    for (auto mode : modes) {
        try {
            ir::compile(image, image.methods.front(), mode);
            CHECK(false);
        } catch (const ir::Error& error) {
            if (error.il_offset != offset || error.status != status) {
                std::fprintf(stderr, "mode %d, expected %d at %u, got %d at %u\n",
                             static_cast<int>(mode), static_cast<int>(status), static_cast<unsigned>(offset),
                             static_cast<int>(error.status), static_cast<unsigned>(error.il_offset));
            }
            CHECK(error.token == token && error.il_offset == offset && error.status == status);
            CHECK(error.reason && *error.reason);
        }
    }
}

template<class Check>
void verify(const Bytes& il, Check check) {
    const auto image = make_image(il);
    for (auto mode : modes) {
        const auto program = ir::compile(image, image.methods.front(), mode);
        CHECK(program.functions.size() == 1 && program.functions[0].method == &image.methods.front());
        check(program);
    }
}

void expect(const ir::Program& program, int32_t arg, int32_t value, uint64_t steps) {
    const auto result = interp::execute(program, &arg, 1);
    CHECK(result.status == 0 && result.value == value && result.steps == steps);
}

void overflow(const ir::Program& program, int32_t arg, uint32_t offset, uint64_t steps) {
    const auto result = interp::execute(program, &arg, 1);
    CHECK(result.status == 6 && result.steps == steps && result.il_offset == offset);
    CHECK(result.method == program.functions[0].method && result.reason);
    CHECK(std::string_view(result.reason) == "System.OverflowException");
}

void reject_malformed() {
    reject({0x02, 0x45, 1, 0, 0}, 1);  // Partial count.
    reject({0x02, 0x45, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, 1);  // Partial final entry.
    reject({0x02, 0x45, 0, 0, 0, 0x40, 0x16, 0x2a}, 1);  // 4 * count wraps in u32.
    reject({0x02, 0x45, 0xff, 0xff, 0xff, 0xff, 0x16, 0x2a}, 1);
    reject({0x02, 0x45, 1, 0, 0, 0, 0, 0, 0, 0x80, 0x16, 0x2a}, 1);
    reject({0x02, 0x45, 1, 0, 0, 0, 0xff, 0xff, 0xff, 0x7f, 0x16, 0x2a}, 1);
    reject({0x02, 0x45, 1, 0, 0, 0, 2, 0, 0, 0, 0x16, 0x2a}, 1);  // At method end.
    reject({0x02, 0x45, 1, 0, 0, 0, 0xff, 0xff, 0xff, 0xff, 0x16, 0x2a}, 1);  // Inside table.
    reject({0x02, 0x45, 1, 0, 0, 0, 1, 0, 0, 0, 0x1f, 3, 0x2a}, 1);  // Inside ldc.i4.s.
    reject({0x2b, 2, 0x02, 0x45, 0, 0, 0, 0, 0x16, 0x2a}, 0);  // br.s into count.
    reject({0x16, 0x2a, 0x45, 1, 0, 0, 0, 1, 0, 0, 0, 0x1f, 3, 0x2a}, 2);  // Dead table.
    reject({0x02, 0x45, 0, 0, 0, 0}, 1);  // Default edge falls off.
    reject({0x45, 0, 0, 0, 0, 0x16, 0x2a}, 0);  // Empty selector stack.

    // Both paths reach IL_000d, one at height 0 and one at height 1.
    reject({0x02, 0x45, 1, 0, 0, 0, 3, 0, 0, 0, 0x17, 0x2b, 0, 0x2b, 0xfe}, 13);
    reject({0x02, 0x28, 0, 0, 0, 0x0a, 0x2a}, 1);  // Nil MemberRef.
    reject({0x02, 0x28, 1, 0, 0, 0x0a, 0x2a}, 1);  // No backing PE metadata.
    reject({0x02, 0x28, 1, 0, 0, 0x04, 0x2a}, 1);  // FieldDef in a call.
    reject({0x02, 0x28, 1, 0, 0}, 1);  // Truncated token.
}

void test_size_boundary() {
    // The exact 1 MiB IL limit allows 262142 entries, all targeting the default block.
    constexpr uint32_t limit = 1024 * 1024;
    static constexpr uint32_t count = (limit - 8) / 4;
    Bytes il(limit, 0);
    il[0] = 0x02;
    il[1] = 0x45;
    for (uint32_t i = 0; i < 4; ++i) {
        il[2 + i] = static_cast<uint8_t>(count >> (8 * i));
    }
    il[limit - 2] = 0x17;
    il[limit - 1] = 0x2a;
    verify(il, [](const ir::Program& program) {
        const auto& f = program.functions[0];
        CHECK(f.switches.size() == 1 && f.switches[0].size() == count);
        CHECK(f.switches[0].front() == 2 && f.switches[0].back() == 2);
        expect(program, static_cast<int32_t>(count - 1), 1, 4);
    });
    il.push_back(0x00);
    reject(il, 0, 7);
}

void test_switch_paths() {
    verify({0x02, 0x45, 0, 0, 0, 0, 0x19, 0x2a}, [](const ir::Program& program) {
        const auto& tables = program.functions[0].switches;
        CHECK(tables.size() == 1 && tables[0].empty());
        expect(program, 0, 3, 4);
        expect(program, -1, 3, 4);
    });

    // Table end IL_0012. Three selectors, two distinct non-default destinations.
    verify({0x02, 0x45, 3, 0, 0, 0, 2, 0, 0, 0, 4, 0, 0, 0, 2, 0, 0, 0,
            0x15, 0x2a, 0x1c, 0x2a, 0x1d, 0x2a}, [](const ir::Program& program) {
        const auto& f = program.functions[0];
        CHECK(f.blocks.size() == 4 && f.code.size() == 8);
        CHECK(f.code[1].op == Op::Switch && f.code[1].il_offset == 1 && f.code[1].target == 0);
        CHECK(f.switches.size() == 1 && f.switches[0] == std::vector<uint32_t>({4, 6, 4}));
        CHECK(f.code[2].il_offset == 18 && f.code[4].il_offset == 20 && f.code[6].il_offset == 22);
        for (int32_t arg : {INT32_MIN, -1, 0, 1, 2, 3, INT32_MAX}) {
            const int32_t value = arg == 1 ? 7 : (arg == 0 || arg == 2 ? 6 : -1);
            interp::Options options;
            options.budget = 2;
            const auto stop = interp::execute(program, &arg, 1, options);
            CHECK(stop.status == 7 && stop.steps == 2 && stop.method == f.method);
            CHECK(stop.il_offset == (value == 7 ? 22u : value == 6 ? 20u : 18u));
            expect(program, arg, value, 4);
        }
    });

    // A live value remains underneath the selector along both paths.
    verify({0x1a, 0x02, 0x45, 1, 0, 0, 0, 2, 0, 0, 0, 0x17, 0x58, 0x2a},
           [](const ir::Program& program) {
        const auto& blocks = program.functions[0].blocks;
        CHECK(blocks.size() == 3 && blocks[1].entry_height == 1 && blocks[2].entry_height == 1);
        expect(program, 0, 4, 4);
        expect(program, 1, 5, 6);
    });

    // Two tables in a single method. Case 0 exits early, case 1 takes
    // the second table, and all other selectors take both default edges.
    verify({0x02, 0x45, 1, 0, 0, 0, 18, 0, 0, 0,
            0x02, 0x45, 2, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0,
            0x15, 0x2a, 0x18, 0x2a, 0x17, 0x2a}, [](const ir::Program& program) {
        const auto& f = program.functions[0];
        CHECK(f.switches.size() == 2 && f.code[1].target != f.code[3].target);
        CHECK(f.switches.at(f.code[1].target) == std::vector<uint32_t>({8}));
        CHECK(f.switches.at(f.code[3].target) == std::vector<uint32_t>({4, 6}));
        expect(program, 0, 1, 4);
        expect(program, 1, 2, 6);
        expect(program, -1, -1, 6);
    });
}

void test_switch_backedge() {
    verify({0x02, 0x45, 1, 0, 0, 0, 0xf6, 0xff, 0xff, 0xff, 0x17, 0x2a},
           [](const ir::Program& program) {
        uint32_t polls = 0;
        interp::Options options;
        options.budget = 7;
        options.user = &polls;
        options.on_safepoint = [](void* user, const metadata::Method& method,
                                  const ir::Instruction& ins, uint32_t depth) noexcept {
            CHECK(method.token == token && depth == 1 && ins.op == Op::Switch && ins.il_offset == 1);
            ++*static_cast<uint32_t*>(user);
        };
        int32_t selector = 0;
        const auto loop = interp::execute(program, &selector, 1, options);
        CHECK(loop.status == 7 && loop.steps == 7 && loop.il_offset == 1 && polls == 3);
        selector = -1;
        const auto exit = interp::execute(program, &selector, 1, options);
        CHECK(exit.status == 0 && exit.value == 1 && exit.steps == 4 && polls == 3);
    });
}

void test_numeric() {
    struct Binary {
        uint8_t opcode;
        int32_t expected;
        int32_t overflow_arg;
    };
    constexpr Binary checked[] = {
        {0xd6, 6, INT32_MAX}, {0xd7, 6, -1}, {0xd8, 8, INT32_MAX},
        {0xd9, 8, -1}, {0xda, 2, INT32_MIN}, {0xdb, 2, 1}
    };
    for (const auto& test : checked) {
        reject({0x02, test.opcode, 0x2a}, 1);
        verify({0x02, 0x18, test.opcode, 0x2a}, [&](const ir::Program& program) {
            const auto& op = program.functions[0].code[2];
            CHECK(op.op == Op::Checked && op.immediate == test.opcode && op.il_offset == 2);
            overflow(program, test.overflow_arg, 2, 3);
            expect(program, 4, test.expected, 4);
        });
    }

    constexpr uint8_t conversions[] = {0x67, 0x68, 0xd1, 0xd2, 0x82, 0x83, 0x84, 0x86,
                                       0x87, 0x88, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8};
    for (uint8_t opcode : conversions) {
        reject({0x00, opcode, 0x2a}, 1);
        verify({0x02, opcode, 0x2a}, [opcode](const ir::Program& program) {
            const auto& op = program.functions[0].code[1];
            CHECK(op.op == Op::Convert && op.immediate == opcode && op.il_offset == 1);
            expect(program, 42, 42, 3);
        });
    }
    verify({0x02, 0xb3, 0x2a}, [](const ir::Program& program) {
        overflow(program, 128, 1, 2);
        overflow(program, -129, 1, 2);
        expect(program, -128, -128, 3);
        expect(program, 127, 127, 3);
    });

    // The first constant's register is overwritten. A repeated load after
    // pop is mandatory, even with redundant constant elimination enabled.
    verify({0x17, 0x18, 0xd6, 0x26, 0x17, 0x2a}, [](const ir::Program& program) {
        expect(program, 0, 1, 6);
    });
    verify({0x15, 0xd2, 0x26, 0x15, 0x2a}, [](const ir::Program& program) {
        expect(program, 0, -1, 5);
    });
}

}  // namespace

int main() try {
    reject_malformed();
    test_size_boundary();
    test_switch_paths();
    test_switch_backedge();
    test_numeric();
    std::puts("TASK-015 synthetic IR verification and execution OK (3 optimization modes)");
    return 0;
} catch (const novaclr::ir::Error& error) {
    std::fprintf(stderr, "unexpected IR failure %d at IL+%u: %s\n", static_cast<int>(error.status),
                 static_cast<unsigned>(error.il_offset), error.reason);
    return EXIT_FAILURE;
}
