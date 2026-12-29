#include "ir/program.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <vector>

namespace {

using novaclr::ir::compile;
using novaclr::ir::Error;
using novaclr::ir::Op;
using novaclr::ir::Optimization;
using novaclr::metadata::Image;

void check(bool condition, int line) {
    if (!condition) {
        std::fprintf(stderr, "IR assertion failed at line %d\n", line);
        std::exit(1);
    }
}

#define CHECK(condition) check((condition), __LINE__)

// Synthetic instruction streams use ECMA-335 III encodings. Prefix bytes test
// that diagnostics use method-relative IL offsets, even across static calls.
void append(Image& image, std::initializer_list<uint8_t> bytes, uint32_t args = 1) {
    auto& method = image.methods.emplace_back();
    method.token = 0x06000000u + static_cast<uint32_t>(image.methods.size());
    method.parameter_count = args;
    method.max_stack = 2;
    method.supported = true;
    image.bytes.push_back(0);
    method.il_offset = image.bytes.size();
    method.il_size = bytes.size();
    image.bytes.insert(image.bytes.end(), bytes);
}

void expect_error(const Image& image, int32_t status, uint32_t offset, uint32_t rid = 1) {
    for (auto mode : {Optimization::None, Optimization::CopyPropagation, Optimization::RedundantConstants}) {
        try {
            compile(image, image.methods[0], mode);
            CHECK(false);
        } catch (const Error& e) {
            CHECK(e.token == 0x06000000u + rid);
            CHECK(e.status == status);
            CHECK(e.il_offset == offset);
            CHECK(e.reason && *e.reason);
        }
    }
}

void reject(std::initializer_list<uint8_t> bytes, int32_t status, uint32_t offset) {
    Image image;
    append(image, bytes);
    expect_error(image, status, offset);
}

void test_rejections() {
    reject({}, 3, 0);
    reject({0x02, 0x20, 1, 2, 3}, 3, 1);           // Truncated constant.
    reject({0x02, 0xfe}, 3, 1);
    reject({0x02, 0xfe, 0x1c, 1, 0, 0}, 3, 1);  // Truncated sizeof token.
    reject({0xfe, 0x1c, 0, 0, 0, 1, 0x2a}, 3, 0);  // Nil TypeRef.
    reject({0xfe, 0x1c, 1, 0, 0, 6, 0x2a}, 3, 0);  // MethodDef.
    reject({0x2b, 3, 0xfe, 0x1c, 1, 0, 0, 1, 0x2a}, 3, 0);  // Inside the token.
    reject({0x38, 0xff, 0xff, 0xff, 0x7f}, 3, 0);
    reject({0x2b, 0xfd}, 3, 0);                   // Before entry.
    reject({0x2b, 0}, 3, 0);                      // Exactly at end.
    reject({0x2b, 1, 0x1f, 0, 0x2a}, 3, 0);       // Into operand.
    reject({0x02, 0x2d, 0xfd}, 3, 1);             // Conditional fallthrough past end.
    reject({0x02, 0x2d, 1, 0x16, 0x2b, 0xfe}, 3, 4); // Inconsistent join.
    reject({0x02, 0x2b, 0xfd}, 3, 0);             // Nonempty backedge to entry.
    reject({0x02, 0x58}, 3, 1);                   // Underflow.
    reject({0x02, 0x25, 0x25}, 3, 2);             // MaxStack.
    reject({0x02, 0x02, 0x2a}, 3, 2);             // Extra value.
    reject({0x2a}, 3, 0);
    reject({0x03, 0x2a}, 3, 0);                   // Missing arg.
    reject({0x06, 0x2a}, 3, 0);                   // Missing local.
    reject({0x02, 0x28, 2, 0, 0, 6, 0x2a}, 3, 1); // Invalid MethodDef.
    reject({0x02, 0x28, 1, 0, 0, 10, 0x2a}, 3, 1); // MemberRef with no metadata tables.
    reject({0x02, 0x14, 0x2a}, 5, 1);             // ldnull.
    reject({0x02, 0xd3}, 3, 1);                        // No consumer.
    reject({0x02, 0x6a, 0x65, 0x2a}, 5, 2);             // neg still leaves an I8.
    reject({0x02, 0x6e, 0x65, 0x10, 0, 0x02, 0x2a}, 5, 2); // Negated I8 cannot overwrite I4.
    reject({0x02, 0x6a, 0x2a}, 5, 1);                  // I8 escapes on return.
    reject({0x02, 0xd3, 0x17, 0x58, 0x69, 0x2a}, 5, 1); // Native arithmetic.
    reject({0x02, 0xe0, 0x00, 0x65, 0x69, 0x2a}, 5, 1); // Nop does not narrow.
    reject({0x02, 0x6e, 0xd3, 0x2a}, 5, 2);            // Still native.
    reject({0x02, 0x6e, 0x10, 0, 0x02, 0x2a}, 5, 1);   // starg I4.
    reject({0x02, 0x6a, 0x25, 0x69, 0x58, 0x2a}, 5, 1); // dup cannot launder I8.
    reject({0x02, 0x6a, 0x28, 1, 0, 0, 6, 0x2a}, 5, 1); // call with I8.
    // Both incoming paths are wide, but differ in width or high bits.
    reject({0x02, 0x2d, 4, 0x02, 0x6a, 0x2b, 2, 0x02, 0xd3, 0xb6, 0x2a}, 5, 9);
    reject({0x02, 0x2d, 4, 0x02, 0x6a, 0x2b, 2, 0x02, 0x6e, 0xb6, 0x2a}, 5, 9);
    reject({0x02, 0x25, 0x2d, 1, 0x6a, 0xb7, 0x2a}, 5, 5); // Branch bypasses conv.i8.
    reject({0x21, 1, 2, 3, 4, 5, 6, 7, 0x2a}, 3, 0); // A ret byte inside ldc.i8 is an operand.
    reject({0x21, 1, 2, 3, 4, 5, 6, 7}, 3, 0); // Truncated high word.
    reject({0x2b, 5, 0x21, 1, 2, 3, 4, 5, 6, 7, 8, 0x69, 0x2a}, 3, 0);
    reject({0x02, 0x6a, 0x02, 0xd3, 0x58, 0x69, 0x2a}, 5, 3); // I8 plus native.
    reject({0x02, 0xd3, 0x02, 0x6e, 0xfe, 1, 0x2a}, 5, 3);    // native == I8.
    reject({0x02, 0x02, 0x6e, 0x61, 0x2a}, 5, 2);             // I4 xor I8.
    reject({0x02, 0x6a, 0x02, 0x6e, 0x62, 0x69, 0x2a}, 5, 3); // Wide shift count.
    reject({0x02, 0x6a, 0x45, 0, 0, 0, 0, 0x02, 0x2a}, 5, 1); // Wide switch selector.
    reject({0x02, 0x6a, 0x25, 0x58, 0x2a}, 5, 3);              // Full sum escapes.
    reject({0x02, 0x6a, 0x25, 0x58, 0x10, 0, 0x02, 0x2a}, 5, 3);
    reject({0x02, 0x6a, 0x25, 0x58, 0x28, 1, 0, 0, 6, 0x2a}, 5, 3);
    reject({0x02, 0x6a, 0x25, 0x58, 0x25, 0x69, 0x58, 0x2a}, 5, 3);
    // Dynamic high storage cannot be confused with a static extension rule.
    reject({0x02, 0x2d, 6, 0x02, 0x6a, 0x25, 0x58, 0x2b, 2, 0x02, 0x6a, 0xb7, 0x2a}, 5, 11);
    reject({0x02, 0x2d, 6, 0x02, 0x6a, 0x25, 0x58, 0x2b, 4, 0x02, 0xd3, 0x25, 0x58, 0xb7, 0x2a}, 5, 13);
    reject({0xff}, 3, 0);
    Image image;
    append(image, {0x02, 0x2a});
    image.methods.front().il_size = SIZE_MAX;
    expect_error(image, 3, 0);
    image.methods.front().il_size = 2;
    image.methods.front().local_count = 1;
    // Declaring an unused local does not read its storage, even without InitLocals.
    CHECK(compile(image, image.methods.front()).functions.front().register_count == 3);
    image.bytes[image.methods.front().il_offset] = 0x06; // ldloc.0 before any store.
    expect_error(image, 5, 0);
    image.methods.front().init_locals = true;
    image.methods.front().locals_i32 = false;
    expect_error(image, 5, 0);
    image.methods.front().locals_i32 = true;
    image.methods.front().local_count = UINT32_MAX;
    expect_error(image, 7, 0);
    image.methods.front().local_count = 0;
    image.methods.front().has_sections = true;
    expect_error(image, 5, 0);
}

void test_c01_blocks() {
    // Release Clamp bytes in DESIGN-004. The second argument is on the right.
    Image image;
    append(image, {0x02, 0x16, 0x2f, 2, 0x16, 0x2a, 0x02, 0x03, 0x31, 2, 0x03, 0x2a, 0x02, 0x2a}, 2);
    const auto program = compile(image, image.methods[0]);
    const auto& f = program.functions[0];
    CHECK(f.register_count == 4 && f.blocks.size() == 5 && f.code.size() == 12);
    CHECK(f.code[2].op == Op::Bge && f.code[2].target == 5 && f.code[5].il_offset == 6);
    CHECK(f.code[7].op == Op::Ble && f.code[7].target == 10 && f.code[10].il_offset == 12);
    CHECK(f.code[7].a == 2 && f.code[7].b == 3);
    for (const auto& block : f.blocks) {
        CHECK(block.entry_height == 0);
    }
}

void test_wide_operands() {
    Image image;
    append(image, {0xfe, 9, 0, 1, 0xfe, 0x0e, 1, 1, 0xfe, 0x0c, 1, 1,
                   0x20, 0, 0, 0, 0x80, 0xfe, 4, 0x2a}, 257);
    image.methods[0].local_count = 258;
    image.methods[0].init_locals = true;
    const auto program = compile(image, image.methods[0]);
    const auto& code = program.functions[0].code;
    CHECK(code[0].a == 256 && code[0].dst == 515);
    CHECK(code[1].dst == 514 && code[2].a == 514);
    CHECK(code[3].immediate == 0x80000000u);
    CHECK(code[4].op == Op::Clt && code[4].a == 515 && code[4].b == 516);
}

void test_join_and_loop() {
    Image image;
    // Both predecessors supply a live i32 at the join. Then store/reload a local.
    append(image, {0x02, 0x2d, 3, 0x15, 0x2b, 2, 0x1f, 0x80, 0x0a, 0x06, 0x2a});
    image.methods[0].local_count = 1;
    image.methods[0].init_locals = true;
    auto program = compile(image, image.methods[0]);
    const auto& f = program.functions[0];
    CHECK(f.blocks.size() == 4 && f.blocks.back().entry_height == 1);
    CHECK(f.code[1].op == Op::BrTrue && f.code[1].target == 4);
    CHECK(f.code[2].immediate == UINT32_MAX && f.code[4].immediate == 0xffffff80u);
    CHECK(f.code[3].target == 5 && f.code[5].il_offset == 8);
    CHECK(f.code[5].dst == 1 && f.code[5].a == 2);
    CHECK(f.code[6].dst == 2 && f.code[6].a == 1);
    CHECK(f.code[7].op == Op::Ret && f.code[7].a == 2);
    Image loop;
    append(loop, {0x38, 0xfb, 0xff, 0xff, 0xff}, 0);
    for (auto mode : {Optimization::None, Optimization::CopyPropagation, Optimization::RedundantConstants}) {
        const auto spin = compile(loop, loop.methods[0], mode);
        CHECK(spin.functions[0].register_count == 0 && spin.functions[0].code[0].target == 0);
    }
}

void test_assignment_paths() {
    // Default, case 0 and case 1 must each assign local 63. Changing any
    // one of the stores to the first bit of the next word is not enough.
    Image choice;
    append(choice, {0x02, 0x45, 2, 0, 0, 0, 5, 0, 0, 0, 10, 0, 0, 0,
                    0x17, 0x13, 63, 0x2b, 8, 0x18, 0x13, 63, 0x2b, 3,
                    0x19, 0x13, 63, 0x11, 63, 0x2a});
    auto& method = choice.methods.front();
    method.local_count = 65;
    for (auto mode : {Optimization::None, Optimization::CopyPropagation, Optimization::RedundantConstants}) {
        const auto program = compile(choice, method, mode);
        const auto& fn = program.functions.front();
        CHECK(is_valid_frame(fn) && fn.frame.stack_begin() == 66 && fn.frame.stack_capacity == 1);
        CHECK(fn.switches.size() == 1 && fn.switches[0].size() == 2);
    }
    for (auto store : {16, 21, 26}) {
        choice.bytes[method.il_offset + store] = 64;
        expect_error(choice, 5, 27);
        choice.bytes[method.il_offset + store] = 63;
    }

    // The first path stores local 65535 and reaches the join at IL_000C.
    // A longer path loses that fact. Revisit two successor blocks without
    // pushing the second constant again or suppressing the eventual load.
    Image delayed;
    append(delayed, {0x02, 0x2d, 4, 0x2b, 0, 0x2b, 5, 0x17, 0xfe, 0x0e, 0xff, 0xff,
                     0x17, 0x2b, 0, 0x2b, 0, 0xfe, 0x0c, 0xff, 0xff, 0x58, 0x2a});
    delayed.methods.front().local_count = 65536;
    expect_error(delayed, 5, 17);
    delayed.methods.front().init_locals = true;
    const auto recovered = compile(delayed, delayed.methods.front());
    CHECK(recovered.functions.front().frame.stack_capacity == 2);

    // An argument store and a caller's local store never assign a callee's local.
    Image calls;
    append(calls, {0x02, 0x0a, 0x06, 0x28, 2, 0, 0, 6, 0x2a});
    append(calls, {0x02, 0x10, 0, 0x06, 0x2a});
    for (auto& part : calls.methods) {
        part.local_count = 1;
    }
    expect_error(calls, 5, 3, 2);
}

void test_assignment_revisit() {
    using novaclr::metadata::MemberIdentity;
    using novaclr::metadata::Method;
    Image image;
    // The longer path never stores local 0. The join must be revisited,
    // but its ldsfld was already linked and the local is never read.
    append(image, {0x02, 0x2d, 4, 0x2b, 0, 0x2b, 2, 0x17, 0x0a, 0x7e, 1, 0, 0, 4, 0x2a});
    append(image, {0x2a}, 0);
    auto& caller = image.methods.front();
    auto& init = image.methods.back();
    caller.local_count = 1;
    caller.type = init.type = "Owner";
    init.name = ".cctor";
    init.flags = 0x1810;
    init.supported = false;
    init.signature_offset = image.bytes.size();
    init.signature_size = 3;
    image.bytes.insert(image.bytes.end(), {0, 0, 1}); // static void()

    unsigned bindings = 0;
    novaclr::ir::Linker linker;
    linker.user = &bindings;
    linker.resolve = [](void*, const Image&, uint32_t, const MemberIdentity&, const Image*&, const Method*&) {
        return int32_t{5};
    };
    linker.initializer = [](void*, const Image& owner, const Method&) { return &owner.methods.back(); };
    linker.field = [](void* user, const Image&, const Method&, uint32_t token, uint32_t& slot) {
        CHECK(token == 0x04000001);
        ++*static_cast<unsigned*>(user);
        slot = 0;
        return int32_t{0};
    };
    for (auto mode : {Optimization::None, Optimization::CopyPropagation, Optimization::RedundantConstants}) {
        bindings = 0;
        const auto program = novaclr::ir::compile_linked(image, caller, linker, mode);
        CHECK(bindings == 1 && program.functions.size() == 2);
        CHECK(program.functions[0].initializer == 1 && is_valid_frame(program.functions[0]));
        CHECK(program.functions[1].frame.returns_void() && is_valid_frame(program.functions[1]));
    }
}

void test_assignment_budgets() {
    // At 65536 locals each block uses 1024 words. Exactly 1024 blocks fit
    // the per-method storage cap. Initialized methods need no assignment bits.
    Image image;
    for (unsigned part = 0; part < 6; ++part) {
        append(image, {});
        auto& method = image.methods.back();
        method.local_count = 65536;
        for (unsigned block = 1; block < 1024; ++block) {
            image.bytes.insert(image.bytes.end(), {0x2b, 0}); // br.s next
        }
        image.bytes.insert(image.bytes.end(), {0x02, 0x2a});
        method.il_size = image.bytes.size() - method.il_offset;
    }
    std::vector<const novaclr::metadata::Method*> roots;
    for (const auto& method : image.methods) {
        roots.push_back(&method);
    }
    // Each root is individually admissible. Together the first five leave
    // too little of the graph budget for the sixth root's entry matrix.
    try {
        compile(image, roots);
        CHECK(false);
    } catch (const Error& e) {
        CHECK(e.status == 7 && e.token == roots.back()->token && e.il_offset == 0);
    }
    auto& last = image.methods.back();
    CHECK(compile(image, last).functions.front().blocks.size() == 1024);
    image.bytes.insert(image.bytes.end() - 2, {0x2b, 0});
    last.il_size += 2;
    try {
        compile(image, last);
        CHECK(false);
    } catch (const Error& e) {
        CHECK(e.status == 7 && e.token == last.token && e.il_offset == 0);
    }
    last.init_locals = true;
    CHECK(compile(image, roots).functions.size() == roots.size());
}

void test_frame_integrity() {
    Image image;
    append(image, {0x02, 0x2a});
    const Image twin = image;
    const auto program = compile(image, image.methods.front());
    const auto& fn = program.functions.front();
    CHECK(is_valid_frame(fn) && fn.frame.stack_capacity == 1 && fn.method->max_stack == 2);
    // The register count and public layout still agree with one another.
    // Only the verifier knows the peak required by the original IL.
    for (uint32_t capacity : {0u, 2u}) {
        auto altered = fn;
        altered.frame.stack_capacity = capacity;
        altered.register_count = altered.frame.register_count();
        CHECK(!is_valid_frame(altered));
    }
    auto foreign = fn;
    foreign.image = &twin;
    CHECK(!is_valid_frame(foreign));
    foreign = fn;
    foreign.method = &twin.methods.front();
    CHECK(!is_valid_frame(foreign));
    foreign.image = nullptr;
    CHECK(!is_valid_frame(foreign));
    CHECK(is_valid_frame(fn));
}

void test_calls() {
    Image image;
    append(image, {0x02, 0x17, 0x28, 2, 0, 0, 6, 0x2a});
    append(image, {0x02, 0x03, 0x59, 0x2a}, 2);
    const auto program = compile(image, image.methods[0]);
    CHECK(program.functions.size() == 2 && program.functions[1].method == &image.methods[1]);
    const auto& call = program.functions[0].code[2];
    CHECK(call.op == Op::Call && call.a == 1 && call.b == 2 && call.dst == 1);
    CHECK(call.target == 1 && call.immediate == 0x06000002 && call.il_offset == 2);
    image.bytes[image.methods[1].il_offset + 1] = 0x26;
    expect_error(image, 3, 2, 2);
    image.methods[1].supported = false;
    expect_error(image, 5, 2);
    Image recursive;
    append(recursive, {0x02, 0x28, 1, 0, 0, 6, 0x2a});
    CHECK(compile(recursive, recursive.methods[0]).functions.size() == 1);
}

void test_optional_integer_binding() {
    using novaclr::metadata::MemberIdentity;
    using novaclr::metadata::Method;
    Image image;
    append(image, {0x02, 0x28, 2, 0, 0, 6, 0x2a});
    append(image, {0x02, 0x2a});
    auto& helper = image.methods[1];
    helper.supported = false;
    helper.narrow_scalar = true;
    helper.signature_offset = image.bytes.size();
    helper.signature_size = 4;
    image.bytes.insert(image.bytes.end(), {0, 1, 4, 5}); // static int8(uint8)

    novaclr::ir::Linker linker;
    linker.resolve = [](void*, const Image&, uint32_t, const MemberIdentity&, const Image*&, const Method*&) {
        CHECK(false);  // All edges are local MethodDef calls.
        return int32_t{5};
    };
    for (auto mode : {Optimization::None, Optimization::CopyPropagation, Optimization::RedundantConstants}) {
        linker.optional_resolver = true;
        const auto graph = novaclr::ir::compile_linked(image, image.methods[0], linker, mode);
        CHECK(!graph.linked && graph.owns_frame(0) && graph.owns_frame(1));
        const auto& code = graph.functions[1].code;
        CHECK(code.size() == 2 && code[0].op == Op::Convert && code[0].immediate == 0xd2);
        CHECK(code[1].op == Op::Ret && code[1].immediate == 0x67);
        linker.optional_resolver = false;
        try {
            (void)novaclr::ir::compile_linked(image, image.methods[0], linker, mode);
            CHECK(false);
        } catch (const Error& e) {
            CHECK(e.status == 5 && e.image == &image && e.token == image.methods[0].token && e.il_offset == 1);
        }
    }
}

void test_multiple_roots() {
    Image image;
    append(image, {0x02, 0x28, 2, 0, 0, 6, 0x2a});
    append(image, {0x02, 0x2a});
    append(image, {0x17, 0x2a});
    const auto& methods = image.methods;
    const std::vector<const novaclr::metadata::Method*> roots{&methods[2], &methods[0], &methods[2]};
    const auto program = compile(image, roots);
    CHECK(program.functions.size() == 3);
    CHECK(program.functions[0].method == &methods[2]);
    CHECK(program.functions[1].method == &methods[0]);
    CHECK(program.functions[1].code[1].target == 2);
    CHECK(program.functions[2].method == &methods[1]);
    Image other = image;
    try {
        compile(other, roots);
        CHECK(false);
    } catch (const Error& e) {
        CHECK(e.status == 2);
    }
}

void test_wide_conversions() {
    for (auto mode : {Optimization::None, Optimization::CopyPropagation, Optimization::RedundantConstants}) {
        Image image;
        append(image, {0x02, 0x8a, 0xb6, 0x6a, 0x69, 0xe0, 0x6d, 0x2a});
        const auto program = compile(image, image.methods[0], mode);
        const auto& code = program.functions[0].code;
        CHECK(code.size() == 8);
        for (size_t i = 0; i < code.size(); ++i) CHECK(code[i].il_offset == i);
        CHECK(code[1].op == Op::Convert && code[1].immediate == 0x8a);
        CHECK(code[2].op == Op::Convert && (code[2].immediate & 0xffu) == 0xb6);
        CHECK(code[2].immediate >> 8 == static_cast<uint32_t>(novaclr::ir::Extension::UnsignedNative));
        CHECK(code[3].op == Op::Convert && code[3].immediate == 0x6a);
        CHECK(code[4].op == Op::Nop);
        CHECK(code[5].op == Op::Convert && code[5].immediate == 0xe0);
        CHECK(code[6].op == Op::Nop);

        // A duplicate can be converted independently. The first I8 remains
        // available underneath a call with one I4 argument.
        Image kept;
        append(kept, {0x02, 0x6e, 0x25, 0x69, 0x28, 2, 0, 0, 6, 0x26, 0x00, 0xd4, 0xb6, 0x2a});
        append(kept, {0x02, 0x2a});
        const auto nested = compile(kept, kept.methods[0], mode);
        const auto& chain = nested.functions[0].code;
        CHECK(chain[7].immediate >> 8 == static_cast<uint32_t>(novaclr::ir::Extension::Unsigned64));
        CHECK(chain[8].immediate >> 8 == static_cast<uint32_t>(novaclr::ir::Extension::UnsignedNative));
    }
}

void test_wide_expressions() {
    using novaclr::ir::Extension;
    using novaclr::ir::wide_operands;
    for (auto mode : {Optimization::None, Optimization::CopyPropagation, Optimization::RedundantConstants}) {
        // A direct conversion chain does not reserve any extra words.
        Image scalar;
        append(scalar, {0x02, 0x6a, 0xd3, 0xb7, 0x2a});
        CHECK(compile(scalar, scalar.methods[0], mode).functions[0].high_words() == 0);
        Image arithmetic;
        append(arithmetic, {0x02, 0x6a, 0x02, 0x6e, 0xd6, 0x25, 0x61, 0xb8, 0x2a});
        const auto program = compile(arithmetic, arithmetic.methods.front(), mode);
        const auto& fn = program.functions.front();
        CHECK(is_valid_frame(fn) && fn.frame.stack_capacity == 2 && fn.high_words() == 2);
        const auto& code = fn.code;
        CHECK(code.size() == 9 && code[4].op == Op::Checked && code[4].il_offset == 4);
        CHECK(code[4].immediate == wide_operands(Extension::Signed64, Extension::Unsigned64, 0xd6));
        CHECK(code[5].op == Op::Move && has_wide_operands(code[5]) && code[5].dst == 2 && code[5].a == 1);
        CHECK(code[6].immediate == wide_operands(Extension::Pair64, Extension::Pair64));
        CHECK(code[7].immediate == wide_operands(Extension::Pair64, Extension::None, 0xb8));

        // Two paths produce complete I8 values using different operators.
        Image choice;
        append(choice, {0x02, 0x2d, 6, 0x02, 0x6a, 0x25, 0x58, 0x2b, 4,
                        0x02, 0x6e, 0x25, 0x59, 0xb7, 0x2a});
        const auto joined = compile(choice, choice.methods[0], mode);
        CHECK(joined.functions[0].high_words() == 1);
        CHECK(joined.functions[0].blocks.back().entry_height == 1);

        Image literal;
        append(literal, {0x21, 0xef, 0xcd, 0xab, 0x89, 0x67, 0x45, 0x23, 0x01,
                         0x02, 0x6a, 0x30, 2, 0x16, 0x2a, 0x17, 0x2a});
        const auto test = compile(literal, literal.methods[0], mode);
        const auto& branch = test.functions[0].code;
        CHECK(branch[0].op == Op::WideConst && branch[0].immediate == 0x89abcdefu &&
              branch[0].target == 0x01234567u);
        CHECK(branch[3].op == Op::Bgt && branch[3].target == 6 && branch[3].il_offset == 11);
        CHECK(branch[3].immediate == wide_operands(Extension::Pair64, Extension::Signed64));
    }
}

void test_optimizations() {
    Image image;
    append(image, {0x02, 0x17, 0x26, 0x17, 0x58, 0x26, 0x02, 0x2a});
    const auto& method = image.methods[0];
    const auto base = compile(image, method);
    const auto copies = compile(image, method, Optimization::CopyPropagation);
    const auto constants = compile(image, method, Optimization::RedundantConstants);
    const auto& code = base.functions[0].code;
    const auto& propagated = copies.functions[0].code;
    const auto& reduced = constants.functions[0].code;
    CHECK(code.size() == 8 && code.size() == propagated.size() && code.size() == reduced.size());
    for (size_t i = 0; i < code.size(); ++i) {
        CHECK(code[i].il_offset == propagated[i].il_offset && code[i].il_offset == reduced[i].il_offset);
    }
    CHECK(code[6].op == Op::Move && propagated[6].op == Op::Nop && propagated[7].a == 0);
    CHECK(code[3].op == Op::Const && reduced[3].op == Op::Nop);
    CHECK(propagated[3].op == Op::Const && reduced[6].op == Op::Move);

    Image overwritten;
    append(overwritten, {0x17, 0x65, 0x26, 0x17, 0x2a});
    const auto changed = compile(overwritten, overwritten.methods[0], Optimization::RedundantConstants);
    CHECK(changed.functions[0].code[3].op == Op::Const);

    // One path skips the first constant. No fact may leak from its block.
    Image branch;
    append(branch, {0x02, 0x2d, 2, 0x17, 0x26, 0x17, 0x2a});
    const auto merged = compile(branch, branch.methods[0], Optimization::RedundantConstants);
    CHECK(merged.functions[0].code[4].op == Op::Const);

    // The join consumes either the constant or argument. The adjacent load
    // cannot be folded into ret because ret is another branch target.
    Image join;
    append(join, {0x02, 0x2d, 3, 0x17, 0x2b, 1, 0x02, 0x2a});
    const auto two_paths = compile(join, join.methods[0], Optimization::CopyPropagation);
    CHECK(two_paths.functions[0].code[4].op == Op::Move);
    CHECK(two_paths.functions[0].code[5].a == 1);
}

}  // namespace

int main() {
    test_rejections();
    test_c01_blocks();
    test_wide_operands();
    test_join_and_loop();
    test_assignment_paths();
    test_assignment_revisit();
    test_assignment_budgets();
    test_frame_integrity();
    test_calls();
    test_optional_integer_binding();
    test_multiple_roots();
    test_wide_conversions();
    test_wide_expressions();
    test_optimizations();
    std::puts("TASK-004 IR verification OK");
}
