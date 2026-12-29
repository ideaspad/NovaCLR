#include "vm/typed/plan.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::vm::typed;

void check(bool condition, int line) {
    if (!condition) {
        std::fprintf(stderr, "decode_test.cpp:%d failed\n", line);
        std::exit(1);
    }
}

#define CHECK(condition) check((condition), __LINE__)

void test_reference_bodies(const Image& image) {
    const Module module(image);
    size_t bodies = 0;
    for (const auto& method : image.methods) {
        if (!method.il_size) {
            continue; // Delegate runtime methods have no IL.
        }
        Function function;
        function.method = &method;
        decode(module, function);
        CHECK(!function.code.empty() && function.code.front().il == 0);
        uint32_t next = 0;
        for (const auto& ins : function.code) {
            CHECK(ins.il >= next && ins.il < method.il_size);
            auto offset = method.il_offset + ins.il;
            if (ins.tail) {
                CHECK(image.bytes.at(offset) == 0xfe && image.bytes.at(offset + 1) == 0x14);
                offset += 2;
            } else if (ins.constraint || ins.read_only) {
                CHECK(image.bytes.at(offset) == 0xfe);
                CHECK(image.bytes.at(offset + 1) == (ins.constraint ? 0x16 : 0x1e));
                offset += ins.constraint ? 6 : 2;
            }
            auto alignment = ins.alignment;
            auto is_volatile = ins.is_volatile;
            while (alignment || is_volatile) {
                CHECK(image.bytes.at(offset) == 0xfe);
                const auto prefix = image.bytes.at(offset + 1);
                offset += 2;
                if (prefix == 0x12) {
                    CHECK(alignment && image.bytes.at(offset) == alignment);
                    ++offset;
                    alignment = 0;
                } else {
                    CHECK(is_volatile && prefix == 0x13);
                    is_volatile = false;
                }
            }
            const auto first = image.bytes.at(offset);
            const uint32_t expected = first == 0xfe ? 0xfe00u | image.bytes.at(offset + 1) : first;
            CHECK(ins.op == expected);
            next = ins.il + 1;
        }
        ++bodies;
    }
    CHECK(bodies == 55 && image.methods.size() == 59);
    std::printf("CSharp14: %zu/%zu methods carry IL, all bodies decoded\n",
                bodies, image.methods.size());
}

// Override only the body being decoded on a private parsed-image copy.
// Use real metadata tables, never execute the synthetic instruction streams.
std::vector<Instruction> sample(Image image, std::initializer_list<uint8_t> bytes,
                                int32_t status = 0, uint32_t offset = 0) {
    const auto candidate = std::find_if(image.methods.begin(), image.methods.end(),
        [](const Method& m) {
            return !(m.flags & 0x10) && !m.parameter_count && !m.local_count && m.il_size;
        });
    CHECK(candidate != image.methods.end());
    auto& method = *candidate;
    method.il_offset = image.bytes.size();
    image.bytes.insert(image.bytes.end(), bytes);
    method.il_size = bytes.size();
    const Module module(image);
    Function function;
    function.method = &method;
    function.code.emplace_back().il = UINT32_MAX;
    try {
        decode(module, function);
        CHECK(status == 0);
        return function.code;
    } catch (const ir::Error& error) {
        CHECK(status && error.status == status && error.token == method.token);
        CHECK(error.il_offset == offset && error.reason);
        CHECK(function.code.size() == 1 && function.code[0].il == UINT32_MAX);
        return {};
    }
}

void test_operands(const Image& image) {
    const auto code = sample(image, {0x02, 0x0f, 0, 0xfe, 0x0a, 0, 0, 0x15,
                                     0x1f, 0x80, 0x20, 1, 2, 3, 4, 0x2a});
    CHECK(code.size() == 7 && code[0].op == 2 && code[1].op == 0x0f);
    CHECK(code[2].op == 0xfe0a && code[2].il == 3 && code[2].operand == 0);
    CHECK(code[3].operand == UINT32_MAX && code[4].operand == 0xffffff80u);
    CHECK(code[5].operand == 0x04030201u && code[6].il == 15);
    sample(image, {0x00, 0xfe}, 3, 1);
    sample(image, {0xfe, 0x0a, 0}, 3);
    sample(image, {0x0e, 1}, 3);
    sample(image, {0x11, 0}, 3);
    sample(image, {0x20, 1, 2, 3}, 3);
    sample(image, {0x28, 0, 0, 0, 6}, 3);
    sample(image, {0x72, 1, 0, 0, 6}, 3);
    sample(image, {0x7b, 1, 0, 0, 6}, 3);
    sample(image, {0x28, 0xff, 0xff, 0xff, 6}, 3);
    sample(image, {0x00, 0x24}, 3, 1);
    sample(image, {0xfe, 0xff}, 3);
    sample(image, {0x21, 0, 0}, 3);
    // arglist is a two-byte instruction. Its calling convention is checked by the verifier.
    const auto args = sample(image, {0xfe, 0x00, 0x26, 0x2a});
    CHECK(args.size() == 3 && args[0].op == 0xfe00 && args[1].il == 2 && args[2].il == 3);
    sample(image, {0x2b, 1, 0xfe, 0x00, 0x2a}, 3); // branch into the FE opcode
}

void test_numbers(const Image& image) {
    const auto values = sample(image, {
        0x21, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x91,
        0x22, 0, 0, 0, 0x80, // negative zero
        0x23, 0x37, 0x13, 0, 0, 0, 0, 0xf8, 0x7f, // NaN with payload
        0x2a
    });
    CHECK(values.size() == 4 && values[3].il == 23);
    CHECK(values[0].op == 0x21 && values[0].wide == 0x9122334455667788ull);
    CHECK(values[1].il == 9 && values[1].op == 0x22 && values[1].wide == 0x80000000u);
    CHECK(values[2].il == 14 && values[2].op == 0x23 && values[2].wide == 0x7ff8000000001337ull);
    sample(image, {0x00, 0x21, 1, 2, 3, 4, 5, 6, 7}, 3, 1);
    sample(image, {0x22, 1, 2, 3}, 3);
    sample(image, {0x23, 1, 2, 3, 4, 5, 6, 7}, 3);
    sample(image, {0x2b, 8, 0x23, 1, 2, 3, 4, 5, 6, 7, 8, 0x2a}, 3);
    const auto ops = sample(image, {
        0x6a, 0x6b, 0x6c, 0x6e, 0x76, 0x85, 0x89, 0x8a, 0x8b, 0xb9, 0xba, 0xc3,
        0xd3, 0xd4, 0xd5, 0xe0, 0x58, 0x64, 0xfe, 3, 0xfe, 5
    });
    CHECK(ops.size() == 20 && ops[18].op == 0xfe03 && ops[19].op == 0xfe05);
}

void test_prefixes(const Image& image) {
    const auto code = sample(image, {
        0x2b, 0, 0xfe, 0x16, 1, 0, 0, 1, 0x6f, 1, 0, 0, 6,
        0xfe, 0x1e, 0x8f, 1, 0, 0, 2, 0x70, 1, 0, 0, 1, 0x2a
    });
    CHECK(code.size() == 5 && code[0].target == 1);
    CHECK(code[1].il == 2 && code[1].op == 0x6f && code[1].operand == 0x06000001);
    CHECK(code[1].constraint == 0x01000001 && !code[1].read_only);
    CHECK(code[2].il == 13 && code[2].op == 0x8f && code[2].operand == 0x02000001);
    CHECK(!code[2].constraint && code[2].read_only);
    CHECK(code[3].il == 20 && code[3].op == 0x70 && code[3].operand == 0x01000001);
    CHECK(!code[3].constraint && !code[3].read_only);
    sample(image, {0x70, 1, 0, 0, 6}, 3);
    sample(image, {0x70, 1, 0, 0}, 3);
    sample(image, {0xfe, 0x16, 1, 0, 0, 1}, 3);
    sample(image, {0xfe, 0x16, 1, 0, 0, 4, 0x6f, 1, 0, 0, 6}, 3);
    sample(image, {0xfe, 0x16, 1, 0, 0, 1, 0x6f, 1, 0, 0, 2}, 3);
    const auto constrained_call = sample(image, {0xfe, 0x16, 1, 0, 0, 1, 0x28, 1, 0, 0, 6});
    CHECK(constrained_call.size() == 1 && constrained_call[0].constraint == 0x01000001);
    CHECK(constrained_call[0].op == 0x28 && constrained_call[0].operand == 0x06000001);
    sample(image, {0xfe, 0x16, 1, 0, 0, 1, 0x28, 1, 0, 0, 4}, 3);
    sample(image, {0xfe, 0x16, 1, 0, 0, 1, 0xfe, 6, 1, 0, 0, 6}, 5);
    sample(image, {0xfe, 0x16, 1, 0, 0, 1, 0x28, 1, 0, 0}, 3);
    sample(image, {0x00, 0xfe, 0x16, 1, 0, 0, 1, 0x2a}, 3, 1);
    sample(image, {0xfe, 0x1e}, 3);
    sample(image, {0xfe, 0x1e, 0x8f, 1, 0, 0, 6}, 3);
    sample(image, {0xfe, 0x1e, 0xfe, 0x1e, 0x8f, 1, 0, 0, 1}, 3);
    sample(image, {0x2b, 6, 0xfe, 0x16, 1, 0, 0, 1, 0x6f, 1, 0, 0, 6}, 3);
    sample(image, {0x2b, 2, 0xfe, 0x1e, 0x8f, 1, 0, 0, 1}, 3);
    sample(image, {0x45, 1, 0, 0, 0, 2, 0, 0, 0, 0xfe, 0x1e, 0x8f, 1, 0, 0, 1}, 3);
}

void test_exceptions_and_addresses(const Image& image) {
    // Only instruction widths and targets are relevant here. Verification
    // separately requires the appropriate stack and protected regions.
    const auto exits = sample(image, {0xdd, 4, 0, 0, 0, 0x7a, 0xfe, 0x1a, 0xdc, 0xde, 0, 0x2a});
    CHECK(exits.size() == 6 && exits[0].target == 4 && exits[4].target == 5);
    CHECK(exits[1].op == 0x7a && exits[1].il == 5);
    CHECK(exits[2].op == 0xfe1a && exits[2].il == 6);
    CHECK(exits[3].op == 0xdc && exits[3].il == 8);
    const auto filter = sample(image, {0x17, 0xfe, 0x11, 0xdc});
    CHECK(filter.size() == 3 && filter[1].op == 0xfe11 && filter[2].il == 3);
    sample(image, {0x2b, 1, 0xfe, 0x11, 0xdc}, 3);
    sample(image, {0xde, 1, 0xfe, 0x1a, 0xdc}, 3);
    sample(image, {0xdc, 0xfe}, 3, 1);
    const auto fields = sample(image, {0xfe, 7, 1, 0, 0, 6, 0x7c, 1, 0, 0, 4, 0x7f, 1, 0, 0, 4});
    CHECK(fields.size() == 3 && fields[0].op == 0xfe07 && fields[0].operand == 0x06000001);
    CHECK(fields[1].il == 6 && fields[1].op == 0x7c && fields[1].operand == 0x04000001);
    CHECK(fields[2].il == 11 && fields[2].op == 0x7f && fields[2].operand == 0x04000001);
    sample(image, {0x00, 0xfe, 7, 1, 0, 0}, 3, 1);
    sample(image, {0xfe, 7, 1, 0, 0, 4}, 3);
    sample(image, {0x7c, 0, 0, 0, 4}, 3);
    sample(image, {0x7f, 0xff, 0xff, 0xff, 4}, 3);
    sample(image, {0x7f, 1, 0, 0, 6}, 3);
    sample(image, {0x2b, 2, 0xfe, 7, 1, 0, 0, 6}, 3);
    sample(image, {0x2b, 4, 0x7c, 1, 0, 0, 4}, 3);
    const std::initializer_list<uint8_t> indirect = {
        0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f,
        0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0xdf
    };
    const auto code = sample(image, indirect);
    CHECK(code.size() == indirect.size());
    for (size_t i = 0; i < code.size(); ++i) {
        CHECK(code[i].il == i && code[i].op == indirect.begin()[i]);
    }
}

void test_size_and_volatile(const Image& image) {
    const auto size = sample(image, {0xfe, 0x1c, 1, 0, 0, 2, 0x2a});
    CHECK(size.size() == 2 && size[0].op == 0xfe1c && size[0].operand == 0x02000001);
    CHECK(size[1].il == 6);
    sample(image, {0xfe, 0x1c, 1, 0, 0}, 3);
    sample(image, {0xfe, 0x1c, 1, 0, 0, 4}, 3);
    sample(image, {0xfe, 0x1c, 0, 0, 0, 2}, 3);
    sample(image, {0x2b, 2, 0xfe, 0x1c, 1, 0, 0, 2}, 3);

    const auto fields = sample(image, {
        0xfe, 0x13, 0x7b, 1, 0, 0, 4, 0xfe, 0x13, 0x7d, 1, 0, 0, 4,
        0xfe, 0x13, 0x7e, 1, 0, 0, 4, 0xfe, 0x13, 0x80, 1, 0, 0, 4, 0x2a
    });
    CHECK(fields.size() == 5 && !fields.back().is_volatile);
    for (size_t i = 0; i < 4; ++i) {
        CHECK(fields[i].il == 7 * i && fields[i].is_volatile && fields[i].operand == 0x04000001);
    }
    const auto other = sample(image, {
        0xfe, 0x13, 0x4a, 0xfe, 0x13, 0xdf, 0xfe, 0x13, 0x71, 1, 0, 0, 2,
        0xfe, 0x13, 0x81, 1, 0, 0, 1
    });
    CHECK(other.size() == 4 && other[0].op == 0x4a && other[1].op == 0xdf);
    CHECK(other[2].is_volatile && other[2].op == 0x71 && other[3].op == 0x81);
    sample(image, {0x00, 0xfe, 0x13}, 3, 1);
    sample(image, {0xfe, 0x13, 0xfe, 0x13, 0x4a}, 3);
    sample(image, {0xfe, 0x13, 0x7f, 1, 0, 0, 4}, 3);
    sample(image, {0xfe, 0x13, 0x7e, 1, 0, 0, 6}, 3);
    sample(image, {0xfe, 0x13, 0x80, 1, 0, 0}, 3);
    sample(image, {0x2b, 2, 0xfe, 0x13, 0x4a}, 3);
}

void test_indirect_call_and_typed_reference(const Image& image) {
    // StandAloneSig table membership is a syntax check. Binding distinguishes
    // a method signature from a local-variable signature in the same table.
    const auto code = sample(image, {
        0x29, 1, 0, 0, 0x11, 0xc6, 1, 0, 0, 2, 0xfe, 0x1d, 0xc2, 1, 0, 0, 1, 0x2a
    });
    CHECK(code.size() == 5 && code[0].op == 0x29 && code[0].operand == 0x11000001);
    CHECK(code[1].il == 5 && code[1].op == 0xc6 && code[1].operand == 0x02000001);
    CHECK(code[2].il == 10 && code[2].op == 0xfe1d);
    CHECK(code[3].il == 12 && code[3].op == 0xc2 && code[3].operand == 0x01000001);
    CHECK(code[4].il == 17);
    sample(image, {0, 0x29, 1, 0, 0}, 3, 1);
    sample(image, {0x29, 1, 0, 0, 6}, 3);
    sample(image, {0x29, 0, 0, 0, 0x11}, 3);
    sample(image, {0x29, 0xff, 0xff, 0xff, 0x11}, 3);
    sample(image, {0x2b, 4, 0x29, 1, 0, 0, 0x11}, 3);
    sample(image, {0xc2, 1, 0, 0, 4}, 3);
    sample(image, {0xc2, 1, 0, 0}, 3);
    sample(image, {0xc6, 1, 0, 0, 6}, 3);
    sample(image, {0xc6, 1, 0, 0}, 3);
    sample(image, {0x2b, 1, 0xfe, 0x1d}, 3);
}

void test_reference_arrays(const Image& image) {
    // newarr, dup, store null at index 0, then load the same element.
    const auto refs = sample(image, {
        0x17, 0x8d, 1, 0, 0, 1, 0x25, 0x16, 0x14, 0xa2, 0x16, 0x9a, 0x2a
    });
    CHECK(refs.size() == 9 && refs[1].operand == 0x01000001);
    CHECK(refs[5].il == 9 && refs[5].op == 0xa2 && refs[6].il == 10);
    CHECK(refs[7].il == 11 && refs[7].op == 0x9a && refs[8].il == 12);
    // Unlike typed ldelem / stelem, these two encodings have no type token.
    const auto mixed = sample(image, {
        0x2b, 6, 0x9a, 0xa4, 1, 0, 0, 2, 0xa2, 0xa3, 1, 0, 0, 1, 0x2a
    });
    CHECK(mixed.size() == 6 && mixed[0].target == 3 && mixed[3].op == 0xa2);
    CHECK(mixed[2].operand == 0x02000001 && mixed[4].operand == 0x01000001);
    sample(image, {0xfe, 0x1e, 0x9a}, 3);
    sample(image, {0xfe, 0x13, 0xa2}, 3);
}

void test_tail_calls(const Image& image) {
    for (uint8_t op : {uint8_t{0x28}, uint8_t{0x29}, uint8_t{0x6f}}) {
        const uint8_t table = op == 0x29 ? 0x11 : 6;
        const auto code = sample(image, {0x2b, 0, 0xfe, 0x14, op, 1, 0, 0, table, 0x2a});
        CHECK(code.size() == 3 && code[0].target == 1);
        CHECK(code[1].tail && code[1].il == 2 && code[1].op == op);
        CHECK(code[1].operand == ((uint32_t{table} << 24) | 1u));
        CHECK(!code[2].tail && code[2].il == 9 && code[2].op == 0x2a);
        sample(image, {0xfe, 0x14, op, 1, 0, 0}, 3);
        sample(image, {0xfe, 0x14, op, 1, 0, 0, 4, 0x2a}, 3);
        sample(image, {0xfe, 0x14, op, 1, 0, 0, table}, 3);
        sample(image, {0, 0xfe, 0x14, op, 1, 0, 0, table, 0, 0x2a}, 3, 1);
    }
    const auto edge = sample(image, {0x2b, 7, 0xfe, 0x14, 0x28, 1, 0, 0, 6, 0x2a});
    CHECK(edge[0].target == 2); // The ret remains independently addressable.
    sample(image, {0xfe, 0x14}, 3);
    sample(image, {0xfe, 0x14, 0xfe}, 3);
    sample(image, {0xfe, 0x14, 0x73, 1, 0, 0, 6, 0x2a}, 3);
    sample(image, {0xfe, 0x14, 0xfe, 0x14, 0x28, 1, 0, 0, 6, 0x2a}, 3);
    sample(image, {0x2b, 1, 0xfe, 0x14, 0x28, 1, 0, 0, 6, 0x2a}, 3);
    sample(image, {0x2b, 2, 0xfe, 0x14, 0x6f, 1, 0, 0, 6, 0x2a}, 3);
    sample(image, {0x45, 1, 0, 0, 0, 2, 0, 0, 0, 0xfe, 0x14, 0x29, 1, 0, 0, 0x11, 0x2a}, 3);
}

void test_memory_prefixes(const Image& image) {
    const auto blocks = sample(image, {
        0xfe, 0x0f, 0xfe, 0x17, 0xfe, 0x18,
        0xfe, 0x12, 1, 0xfe, 0x13, 0xfe, 0x17,
        0xfe, 0x13, 0xfe, 0x12, 2, 0xfe, 0x18,
        0xfe, 0x12, 4, 0x4a, 0xfe, 0x13, 0xfe, 0x17, 0x2a
    });
    CHECK(blocks.size() == 8 && blocks[0].op == 0xfe0f);
    CHECK(blocks[1].op == 0xfe17 && blocks[2].op == 0xfe18);
    CHECK(blocks[3].il == 6 && blocks[3].op == 0xfe17);
    CHECK(blocks[3].alignment == 1 && blocks[3].is_volatile);
    CHECK(blocks[4].il == 13 && blocks[4].op == 0xfe18);
    CHECK(blocks[4].alignment == 2 && blocks[4].is_volatile);
    CHECK(blocks[5].il == 20 && blocks[5].alignment == 4 && !blocks[5].is_volatile);
    CHECK(blocks[6].il == 24 && !blocks[6].alignment && blocks[6].is_volatile);
    CHECK(blocks[7].il == 28 && !blocks[7].alignment && !blocks[7].is_volatile);
    const auto edge = sample(image, {0x2b, 0, 0xfe, 0x12, 1, 0xfe, 0x13, 0x7b, 1, 0, 0, 4});
    CHECK(edge[0].target == 1 && edge[1].il == 2 && edge[1].operand == 0x04000001);
    sample(image, {0xfe, 0x12}, 3);
    sample(image, {0xfe, 0x12, 1}, 3);
    sample(image, {0xfe, 0x12, 1, 0xfe}, 3);
    sample(image, {0xfe, 0x12, 0, 0x4a}, 3);
    sample(image, {0xfe, 0x12, 3, 0x4a}, 3);
    sample(image, {0xfe, 0x12, 8, 0x4a}, 3);
    sample(image, {0xfe, 0x12, 1, 0x7e, 1, 0, 0, 4}, 3); // static field
    sample(image, {0xfe, 0x13, 0xfe, 0x12, 1, 0x80, 1, 0, 0, 4}, 3);
    sample(image, {0xfe, 0x12, 1, 0xfe, 0x0f}, 3);
    sample(image, {0xfe, 0x12, 1, 0xfe, 0x12, 2, 0x54}, 3);
    sample(image, {0xfe, 0x13, 0xfe, 0x12, 1, 0xfe, 0x13, 0x54}, 3);
    sample(image, {0, 0xfe, 0x13, 0xfe, 0x12, 1, 0x71, 1, 0, 0}, 3, 1);
    // Only the first byte of the entire prefixed instruction is a legal target.
    for (uint8_t byte = 1; byte < 7; ++byte) {
        sample(image, {0x2b, byte, 0xfe, 0x12, 1, 0xfe, 0x13, 0xfe, 0x17}, 3);
    }
    sample(image, {0x45, 1, 0, 0, 0, 2, 0, 0, 0, 0xfe, 0x13, 0xfe, 0x12, 1, 0x54}, 3);
}

void test_branch_boundaries(const Image& image) {
    // Both offsets are relative to IL_000D. Target the switch and the ret.
    const auto table = sample(image, {0x45, 2, 0, 0, 0, 0xf3, 0xff, 0xff, 0xff,
                                      2, 0, 0, 0, 0x1f, 1, 0x2a});
    CHECK(table.size() == 3 && table[0].targets.size() == 2);
    CHECK(table[0].targets[0] == 0 && table[0].targets[1] == 2);
    const auto edges = sample(image, {0x2b, 5, 0x38, 0xf9, 0xff, 0xff, 0xff, 0xde, 0, 0x2a});
    CHECK(edges[0].target == 2 && edges[1].target == 0 && edges[2].target == 3);
    const auto empty = sample(image, {0x45, 0, 0, 0, 0, 0x2a});
    CHECK(empty[0].targets.empty() && empty[1].il == 5);
    sample(image, {0x2b, 1, 0xfe, 1, 0x2a}, 3); // FE's second byte
    sample(image, {0x2a, 0x2b, 1, 0x1f, 0, 0x2a}, 3, 1); // dead edge into operand
    sample(image, {0x2b, 0}, 3);
    sample(image, {0xdd, 0, 0, 0, 0x80}, 3);
    sample(image, {0x45, 0xff, 0xff, 0xff, 0xff}, 3);
    sample(image, {0x45, 1, 0, 0, 0, 0xf8, 0xff, 0xff, 0xff, 0x2a}, 3);
}

}  // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 2);
    std::ifstream input(argv[1], std::ios::binary);
    CHECK(input.good());
    const std::vector<uint8_t> data(std::istreambuf_iterator<char>{input}, {});
    const auto image = metadata::parse_image(data.data(), data.size());
    test_reference_bodies(image);
    test_operands(image);
    test_numbers(image);
    test_prefixes(image);
    test_size_and_volatile(image);
    test_reference_arrays(image);
    test_tail_calls(image);
    test_indirect_call_and_typed_reference(image);
    test_memory_prefixes(image);
    test_exceptions_and_addresses(image);
    test_branch_boundaries(image);
    std::puts("typed IL operands and branch boundaries OK");
    return 0;
} catch (const ir::Error& error) {
    std::fprintf(stderr, "%d %08x IL_%04x: %s\n", error.status, error.token,
                 error.il_offset, error.reason);
    return 1;
} catch (const metadata::ParseError& error) {
    std::fprintf(stderr, "metadata at %zu: %s\n", error.offset, error.reason);
    return 1;
}
