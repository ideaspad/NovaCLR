#include "il/eh_verify.h"
#include "il/verify.h"
#include "metadata/cli_pe.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>

namespace {

using novaclr::Error;
using novaclr::Failure;
using novaclr::ir::ExceptionRegion;
using Files = std::vector<std::uint8_t>;
using Clauses = std::vector<ExceptionRegion>;

void require(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "EH verifier: %s\n", message);
        std::exit(1);
    }
}

void verify(const Files& bytes, const Clauses& regions) {
    const auto decoded = novaclr::il::decode({bytes.data(), static_cast<std::uint32_t>(bytes.size())});
    novaclr::il::verify_regions(decoded, regions);
}

void reject(const Files& bytes, const Clauses& regions, std::uint32_t expected) {
    // Decode must succeed independently. Otherwise the structural verifier
    // might appear to reject an edge without ever inspecting the regions.
    const auto decoded = novaclr::il::decode({bytes.data(), static_cast<std::uint32_t>(bytes.size())});
    try {
        novaclr::il::verify_regions(decoded, regions);
    } catch (const Failure& failure) {
        if (failure.code == Error::BadImage && failure.il_offset == expected &&
            failure.file_offset == novaclr::unknown_offset) {
            return;
        }
        std::fprintf(stderr, "Expected IL_%04x, got IL_%04x (%s)\n", expected, failure.il_offset, failure.reason);
        std::exit(1);
    }
    std::fprintf(stderr, "Expected rejection at IL_%04x\n", expected);
    std::exit(1);
}

void check_unwind(const char* path) {
    // Locked KernelCases.dll from docs/evidence/kernel-contracts.md.
    std::ifstream stream(path, std::ios::binary);
    Files file(4608);
    stream.read(reinterpret_cast<char*>(file.data()), static_cast<std::streamsize>(file.size()));
    require(stream.good() && stream.peek() == EOF, "unexpected fixture");
    const novaclr::metadata::CliPe image({file.data(), static_cast<std::uint32_t>(file.size())});
    const auto body = image.body(0x21ec);
    require(body.il.size == 69 && body.clauses.size() == 2, "Unwind method shape");
    Clauses regions;
    for (const auto& c : body.clauses) {
        regions.push_back({c.flags, c.try_offset, c.try_length, c.handler_offset,
                           c.handler_length, c.class_token_or_filter_offset});
    }
    require(regions == Clauses{{1, 6, 9, 41, 6, 15}, {2, 6, 41, 47, 14, 0}},
            "Unwind nested filter and finally");
    const Files original(body.il.data, body.il.data + body.il.size);
    verify(original, regions);
    auto bytes = original;
    bytes[13] = 0x2b; // br.s out of both tries instead of leave.s.
    reject(bytes, regions, 13);
    bytes = original;
    bytes[46] = 0; // leave.s into finally.
    reject(bytes, regions, 45);
    bytes = original;
    bytes[60] = 0; // fall through from the cleanup.
    reject(bytes, regions, 60);
    bytes = original;
    bytes[39] = bytes[40] = 0; // remove last endfilter.
    reject(bytes, regions, 40);
    auto changed = regions;
    changed[0].try_offset = 8; // inside the call operand.
    reject(original, changed, 8);
    changed = regions;
    std::reverse(changed.begin(), changed.end());
    reject(original, changed, 6);
    verify(original, regions);
}

void check_edges() {
    // Enter a try at its first instruction, then exit through a finally.
    const Clauses cleanup{{2, 2, 3, 5, 1, 0}};
    verify({0x2b, 0, 0, 0xde, 1, 0xdc, 0x2a}, cleanup);
    reject({0x2b, 1, 0, 0xde, 1, 0xdc, 0x2a}, cleanup, 0); // into middle of try
    reject({0x2b, 3, 0, 0xde, 1, 0xdc, 0x2a}, cleanup, 0); // into handler
    reject({0x2b, 0, 0, 0, 0, 0xdc, 0x2a}, cleanup, 4);    // fall through
    reject({0x2b, 0, 0x2a, 0xde, 1, 0xdc, 0x2a}, cleanup, 2);
    reject({0x16, 0x45, 1, 0, 0, 0, 3, 0, 0, 0, 0xde, 1, 0xdc, 0x2a},
           {{2, 0, 12, 12, 1, 0}}, 1); // switch exits try
    // A leave may exit an inner try inside cleanup but cannot exit the cleanup.
    const Clauses nested{{2, 2, 2, 4, 1, 0}, {2, 0, 2, 2, 4, 0}};
    verify({0xde, 4, 0xde, 1, 0xdc, 0xdc, 0x2a}, nested);
    reject({0xde, 4, 0xde, 2, 0xdc, 0xdc, 0x2a}, nested, 2);
    verify({0xde, 2, 0x14, 0x7a, 0x2a}, {{4, 0, 2, 2, 2, 0}});
    // Two handlers for the same try. A leave from its own catch may re-enter
    // that try at a non-initial instruction (ECMA-335 III.3.46).
    const Clauses catches{{0, 0, 4, 4, 3, 10}, {0, 0, 4, 7, 3, 11}};
    Files loop{0, 0, 0xde, 6, 0x26, 0xde, 0xfa, 0x26, 0xfe, 0x1a, 0x2a};
    verify(loop, catches);
    loop[6] = 0; // enter the sibling handler
    reject(loop, catches, 5);
    loop[6] = 0xfa;
    auto mixed = catches;
    mixed[1].flags = 2;
    mixed[1].type_or_filter = 0;
    reject(loop, mixed, 0);
}

novaclr::ir::CheckedMethod checked(const Files& bytes, const Clauses& regions,
                                   std::uint32_t max_stack = 1,
                                   std::uint32_t exception_type = 17) {
    novaclr::il::ManagedInput managed{};
    managed.regions = regions;
    managed.exception_type = exception_type;
    novaclr::il::VerifyInput input{};
    input.il = {bytes.data(), static_cast<std::uint32_t>(bytes.size())};
    input.returns_value = false;
    input.max_stack = max_stack;
    input.managed = &managed;
    return novaclr::il::verify(input);
}

void reject_typed(const Files& bytes, const Clauses& regions, Error code, std::uint32_t expected,
                  std::uint32_t max_stack = 1, std::uint32_t exception_type = 17) {
    verify(bytes, regions);
    try {
        (void)checked(bytes, regions, max_stack, exception_type);
    } catch (const Failure& f) {
        if (f.code == code && f.il_offset == expected) {
            return;
        }
        std::fprintf(stderr, "Expected typed failure %d at IL_%04x, got %d at IL_%04x (%s)\n",
                     static_cast<int>(code), expected, static_cast<int>(f.code), f.il_offset, f.reason);
        std::exit(1);
    }
    std::fprintf(stderr, "Expected typed rejection at IL_%04x\n", expected);
    std::exit(1);
}

void check_typed_entries() {
    // throw null, filter returns true, matching handler discards its object
    // via leave, then the outer finally returns to a void ret.
    const Files bytes{0x14, 0x7a, 0x26, 0x17, 0xfe, 0x11, 0, 0xde, 1, 0xdc, 0x2a};
    const Clauses clauses{{1, 0, 2, 6, 3, 2}, {2, 0, 9, 9, 1, 0}};
    const auto method = checked(bytes, clauses);
    require(method.regions == clauses, "regions lost in typed IR");
    unsigned entries = 0;
    for (const auto& block : method.blocks) {
        const auto il = method.instructions.at(block.first).il_offset;
        if (il == 2 || il == 6) {
            require(block.stack_height == 1, "filter or handler exception not pushed");
            ++entries;
        } else if (il == 0 || il == 9 || il == 10) {
            require(block.stack_height == 0, "unexpected stack across leave or finally");
            ++entries;
        }
    }
    require(entries == 5, "missing typed EH blocks");
    auto incorrect = bytes;
    incorrect[3] = 0x14; // null instead of int32 at endfilter
    reject_typed(incorrect, clauses, Error::BadImage, 4);
    reject_typed(bytes, clauses, Error::Unsupported, 2, 1, 0); // missing filter exception type

    // leave clears a non-empty evaluation stack before entering finally and target.
    const Files leave_nonempty{0x17, 0x18, 0xde, 1, 0xdc, 0x2a};
    const Clauses leave_clauses{{2, 0, 4, 4, 1, 0}};
    const auto cleared = checked(leave_nonempty, leave_clauses, 2);
    unsigned cleared_blocks = 0;
    for (const auto& block : cleared.blocks) {
        const auto il = cleared.instructions.at(block.first).il_offset;
        if (il == 0 || il == 4 || il == 5) {
            require(block.stack_height == 0, "leave did not empty stack at finally/target");
            ++cleared_blocks;
        }
    }
    require(cleared_blocks == 3, "missing cleared leave blocks");

    // fault handler starts with empty stack; endfinally requires empty stack.
    const Files fault_bytes{0x14, 0x7a, 0xdc, 0x2a};
    const Clauses fault_clauses{{4, 0, 2, 2, 1, 0}};
    const auto fault_ir = checked(fault_bytes, fault_clauses);
    bool saw_fault = false;
    for (const auto& block : fault_ir.blocks) {
        if (fault_ir.instructions.at(block.first).il_offset == 2) {
            require(block.stack_height == 0, "fault handler must enter with empty stack");
            saw_fault = true;
        }
    }
    require(saw_fault, "missing fault handler block");
    reject_typed({0xde, 2, 0x17, 0xdc, 0x2a}, {{2, 0, 2, 2, 2, 0}}, Error::BadImage, 3);

    // catch pushes the bound exception type; rethrow requires an empty stack.
    const Clauses catch_clauses{{0, 0, 2, 2, 3, 23}};
    (void)checked({0x14, 0x7a, 0x26, 0xfe, 0x1a, 0x2a}, catch_clauses);
    reject_typed({0x14, 0x7a, 0x00, 0xfe, 0x1a, 0x2a}, catch_clauses, Error::BadImage, 3);
}

void check_invalid_shapes() {
    reject({0x2a, 0xfe, 0x1a}, {}, 1); // even dead rethrow needs a catch
    reject({0xdc}, {}, 0);
    reject({0xfe, 0x11}, {}, 0);
    reject({0x00}, {}, 0);
    reject({0xde, 2, 0, 0xdc, 0x2a}, {{2, 0, UINT32_MAX, 2, 2, 0}}, 0);
    reject({0xde, 2, 0, 0xdc, 0x2a}, {{2, 0, 3, 2, 2, 0}}, 2);
    reject({0xde, 2, 0, 0xdc, 0x2a}, {{2, 0, 2, 2, 2, 0}, {2, 0, 2, 2, 2, 0}}, 0);
    reject({0xdc, 0xde, 0, 0x2a}, {{2, 1, 2, 0, 1, 0}}, 0); // handler at method entry
    reject({0xde, 3, 0xfe, 0x0f, 0xdc, 0x2a}, {{2, 0, 2, 2, 3, 0}}, 2);
    reject({0xfe, 0x13, 0x7e, 1, 0, 0, 4, 0x26, 0xde, 1, 0xdc, 0x2a},
           {{2, 2, 8, 10, 1, 0}}, 2); // split prefix from ldsfld
    reject({0xde, 7, 0xfe, 0x11, 0xfe, 0x11, 0x26, 0xde, 0, 0x2a},
           {{1, 0, 2, 6, 3, 2}}, 2); // duplicate endfilter
}

void check_nested_and_handler_restrictions() {
    // Nested EH region inside a filter is forbidden.
    reject({0xde, 9, 0xde, 1, 0xdc, 0x17, 0xfe, 0x11, 0x26, 0xde, 0, 0x2a},
           {{2, 2, 2, 4, 1, 0}, {1, 0, 2, 8, 3, 2}}, 2);

    // rethrow is legal inside a try nested in catch and inside a filter's handler,
    // but illegal inside finally, fault, or filter nested in catch.
    verify({0xde, 7, 0xfe, 0x1a, 0x26, 0xde, 0, 0xde, 0, 0x2a},
           {{0, 2, 2, 4, 3, 11}, {0, 0, 2, 2, 7, 10}});
    verify({0xde, 6, 0x26, 0x17, 0xfe, 0x11, 0xfe, 0x1a, 0x2a},
           {{1, 0, 2, 6, 2, 2}});
    const Files rethrow_in_cleanup{0xde, 7, 0xde, 3, 0xfe, 0x1a, 0xdc, 0xde, 0, 0x2a};
    reject(rethrow_in_cleanup, {{2, 2, 2, 4, 3, 0}, {0, 0, 2, 2, 7, 10}}, 4);
    reject(rethrow_in_cleanup, {{4, 2, 2, 4, 3, 0}, {0, 0, 2, 2, 7, 10}}, 4);
    reject({0xde, 11, 0xde, 7, 0xfe, 0x1a, 0xfe, 0x11, 0x26, 0xde, 0, 0xde, 0, 0x2a},
           {{1, 2, 2, 8, 3, 4}, {0, 0, 2, 2, 11, 10}}, 4);

    // endfinally inside a try nested in finally is rejected.
    reject({0xde, 5, 0xdc, 0x26, 0xde, 0, 0xdc, 0x2a},
           {{0, 2, 1, 3, 3, 10}, {2, 0, 2, 2, 5, 0}}, 2);

    // localloc is permitted structurally inside a top-level try, but forbidden in
    // catch, fault, filter, and any try nested inside a catch.
    verify({0x17, 0xfe, 0x0f, 0x26, 0xde, 1, 0xdc, 0x2a}, {{2, 0, 6, 6, 1, 0}});
    reject({0xde, 5, 0xfe, 0x0f, 0x26, 0xde, 0, 0x2a}, {{0, 0, 2, 2, 5, 10}}, 2);
    reject({0xde, 3, 0xfe, 0x0f, 0xdc, 0x2a}, {{4, 0, 2, 2, 3, 0}}, 2);
    reject({0xde, 7, 0xfe, 0x0f, 0xfe, 0x11, 0x26, 0xde, 0, 0x2a}, {{1, 0, 2, 6, 3, 2}}, 2);
    reject({0xde, 9, 0xfe, 0x0f, 0xde, 3, 0x26, 0xde, 0, 0xde, 0, 0x2a},
           {{0, 2, 4, 6, 3, 11}, {0, 0, 2, 2, 9, 10}}, 2);

    // ret, jmp, and tail. are forbidden inside any exception region.
    reject({0xde, 1, 0x2a, 0x2a}, {{0, 0, 2, 2, 1, 10}}, 2);
    reject({0x27, 1, 0, 0, 6, 0xdc, 0x2a}, {{2, 0, 5, 5, 1, 0}}, 0);
    reject({0xfe, 0x14, 0x28, 1, 0, 0, 6, 0x2a, 0xdc, 0x2a}, {{2, 0, 8, 8, 1, 0}}, 0);

    // leave cannot escape filter or fault, but may stay within filter or outside EH.
    verify({0xde, 0, 0x2a}, {});
    Files filter_leave{0xde, 8, 0xde, 6, 0x17, 0xfe, 0x11, 0x26, 0xde, 0, 0x2a};
    reject(filter_leave, {{1, 0, 2, 7, 3, 2}}, 2);
    filter_leave[3] = 0; // target IL 4 stays inside filter [2, 7)
    verify(filter_leave, {{1, 0, 2, 7, 3, 2}});
    reject({0xde, 3, 0xde, 1, 0xdc, 0x2a}, {{4, 0, 2, 2, 3, 0}}, 2);

    // leave from catch may enter a nested try inside its own try at the inner try's
    // start, but not into the middle of the inner try.
    Files catch_reenter{0x00, 0x00, 0xde, 1, 0xdc, 0xde, 3, 0x26, 0xde, 0xf7, 0x2a};
    const Clauses reenter_clauses{{2, 1, 3, 4, 1, 0}, {0, 0, 7, 7, 3, 10}};
    verify(catch_reenter, reenter_clauses);
    catch_reenter[9] = 0xf8; // target IL 2 is inside inner try [1, 4)
    reject(catch_reenter, reenter_clauses, 8);
}

void check_clause_table_rules() {
    // Multi-catch shared try rejects an inner clause interleaved between siblings.
    const Files multi{0xde, 1, 0xdc, 0x00, 0xde, 6, 0x26, 0xde, 3, 0x26, 0xde, 0, 0x2a};
    verify(multi, {{2, 0, 2, 2, 1, 0}, {0, 0, 6, 6, 3, 10}, {0, 0, 6, 9, 3, 11}});
    reject(multi, {{0, 0, 6, 6, 3, 10}, {2, 0, 2, 2, 1, 0}, {0, 0, 6, 9, 3, 11}}, 0);

    // Inner clause nested in a catch must precede its enclosing clause.
    const Files nested_in_catch{0xde, 7, 0xde, 3, 0x26, 0xde, 0, 0xde, 0, 0x2a};
    verify(nested_in_catch, {{0, 2, 2, 4, 3, 11}, {0, 0, 2, 2, 7, 10}});
    reject(nested_in_catch, {{0, 0, 2, 2, 7, 10}, {0, 2, 2, 4, 3, 11}}, 2);

    // Descriptor validation: flags, operands, filter range, entry, and shared starts.
    reject({0xde, 1, 0xdc, 0x2a}, {{2, 0, 2, 2, 1, 7}}, 2);
    reject({0xde, 1, 0xdc, 0x2a}, {{4, 0, 2, 2, 1, 7}}, 2);
    reject({0xde, 3, 0x26, 0xde, 0, 0x2a}, {{0, 0, 2, 2, 3, 0}}, 2);
    reject({0xde, 1, 0xdc, 0x2a}, {{3, 0, 2, 2, 1, 0}}, 2);
    reject({0xde, 1, 0xdc, 0x2a}, {{8, 0, 2, 2, 1, 0}}, 2);
    reject({0xde, 6, 0x26, 0x17, 0xfe, 0x11, 0xfe, 0x1a, 0x2a}, {{1, 0, 2, 2, 6, 2}}, 2);
    reject({0xde, 6, 0x26, 0x17, 0xfe, 0x11, 0xfe, 0x1a, 0x2a}, {{1, 0, 2, 2, 6, 4}}, 2);
    reject({0x26, 0x17, 0xfe, 0x11, 0x26, 0xde, 2, 0xde, 0, 0x2a}, {{1, 7, 2, 4, 3, 0}}, 0);
    reject({0xde, 6, 0x26, 0x17, 0xfe, 0x11, 0xfe, 0x1a, 0x2a},
           {{0, 0, 2, 2, 6, 10}, {1, 0, 2, 6, 2, 2}}, 2);
}

}  // namespace

int main(int argc, char** argv) {
    require(argc == 2, "expected KernelCases.dll");
    try {
        check_unwind(argv[1]);
        check_edges();
        check_invalid_shapes();
        check_nested_and_handler_restrictions();
        check_clause_table_rules();
        check_typed_entries();
    } catch (const Failure& f) {
        std::fprintf(stderr, "Unexpected failure at IL_%04x: %s\n", f.il_offset, f.reason);
        return 1;
    }
    std::puts("EH verifier: Unwind, lexical regions and control flow passed");
    return 0;
}
