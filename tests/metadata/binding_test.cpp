#include "interp/execute.h"
#include "ir/program.h"
#include "metadata/image.h"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace ir = novaclr::ir;
namespace interp = novaclr::interp;
using novaclr::metadata::Image;
using novaclr::metadata::Method;
using Bytes = std::vector<uint8_t>;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

const Method& resolve(const Image& image, const char* name) {
    const Method* method = nullptr;
    CHECK(resolve_method(image, "Rules", name, "i32(i32)", method) == 0);
    CHECK(method && method->type == "Rules" && method->name == name);
    CHECK(method->signature == "i32(i32)" && method->supported);
    return *method;
}

// Keep the expected method pointers tied to this module, even when another
// image has the same assembly identity, MethodDef token and call operand.
struct Chain {
    const Method* tick;
    const Method* damage;
    const Method* leaf;
};

void check_edge(const Image& image, const ir::Program& program, const Method* caller,
                uint32_t offset, const Method* target) {
    CHECK(caller->il_size == 9);
    const auto start = caller->il_offset + offset;
    CHECK(image.bytes.at(start) == 0x28);
    uint32_t operand = 0;
    for (uint32_t i = 0; i < 4; ++i) {
        operand |= uint32_t{image.bytes.at(start + 1 + i)} << (8 * i);
    }
    CHECK(operand == target->token);
    unsigned matches = 0;
    for (const auto& function : program.functions) {
        if (function.method != caller) {
            continue;
        }
        for (const auto& op : function.code) {
            if (op.op == ir::Op::Call) {
                CHECK(op.il_offset == offset && op.immediate == operand && op.b == 1);
                CHECK(program.functions.at(op.target).method == target);
                ++matches;
            }
        }
    }
    CHECK(matches == 1);
}

struct Trace {
    Chain chain;
    unsigned calls = 0;
    bool valid = true;

    static void observe(void* user, const Method& caller, const ir::Instruction& call,
                        const Method& callee) noexcept {
        auto& trace = *static_cast<Trace*>(user);
        const auto& path = trace.chain;
        const bool first = trace.calls == 0;
        trace.valid = trace.valid && trace.calls < 2 &&
                      &caller == (first ? path.tick : path.damage) &&
                      &callee == (first ? path.damage : path.leaf) &&
                      call.il_offset == (first ? 1u : 3u) && call.immediate == callee.token;
        ++trace.calls;
    }
};

void execute_cases(const ir::Program& program, Chain path, int32_t factor, int32_t bias) {
    // Original Release IL offsets from the DheStudy fixtures, in dynamic order.
    struct Step { const Method* method; uint32_t offset; };
    const Step steps[] = {
        {path.tick, 0}, {path.tick, 1},
        {path.damage, 0}, {path.damage, 1}, {path.damage, 2}, {path.damage, 3},
        {path.leaf, 0}, {path.leaf, 1}, {path.leaf, 2}, {path.leaf, 3},
        {path.damage, 8}, {path.tick, 6}, {path.tick, 7}, {path.tick, 8}
    };
    int32_t input = 0;
    interp::Options options;
    for (size_t i = 0; i < std::size(steps); ++i) {
        options.budget = i;
        auto result = interp::execute(program, &input, 1, options);
        CHECK(result.status == 7 && result.steps == i);
        CHECK(result.method == steps[i].method && result.il_offset == steps[i].offset);
    }
    options.budget = std::size(steps);
    options.max_depth = 2;
    auto limited = interp::execute(program, &input, 1, options);
    CHECK(limited.status == 7 && limited.steps == 6);
    CHECK(limited.method == path.damage && limited.il_offset == 3);

    options.max_depth = 3;
    options.on_call = Trace::observe;
    for (input = -500; input <= 500; ++input) {
        Trace trace{path};
        options.user = &trace;
        auto result = interp::execute(program, &input, 1, options);
        CHECK(result.status == 0 && result.steps == std::size(steps));
        CHECK(result.value == factor * input + bias);
        CHECK(trace.valid && trace.calls == 2);
    }
}

void reject_nil_target(Image image, ir::Optimization mode) {
    const auto& damage = resolve(image, "Damage");
    // Keep the MethodDef table tag but replace its row number with zero.
    for (unsigned i = 4; i <= 6; ++i) {
        image.bytes.at(damage.il_offset + i) = 0;
    }
    try {
        ir::compile(image, resolve(image, "Tick"), mode);
    } catch (const ir::Error& error) {
        CHECK(error.status == 3 && error.token == damage.token && error.il_offset == 3);
        return;
    }
    throw std::runtime_error("accepted nil MethodDef");
}

struct Observation {
    uint32_t token;
    uint32_t target;
    Bytes damage_il;
    std::array<uint8_t, 16> mvid;
};

Observation verify(const std::string& root, const char* variant, int32_t factor, int32_t bias) {
    std::ifstream file(root + "/" + variant + "/Rules.dll", std::ios::binary);
    CHECK(file);
    Bytes bytes(std::istreambuf_iterator<char>{file}, {});
    const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    CHECK(image.assembly_name == "Rules" && image.module_name == "Rules.dll");
    Chain path{&resolve(image, "Tick"), &resolve(image, "Damage"),
               &resolve(image, bias == 8 ? "Other" : "Armor")};
    for (auto mode : {ir::Optimization::None, ir::Optimization::CopyPropagation,
                      ir::Optimization::RedundantConstants}) {
        const auto program = ir::compile(image, *path.tick, mode);
        CHECK(program.functions.size() == 3 && program.functions.front().method == path.tick);
        check_edge(image, program, path.tick, 1, path.damage);
        check_edge(image, program, path.damage, 3, path.leaf);
        reject_nil_target(image, mode);
        execute_cases(program, path, factor, bias);
    }
    const auto* il = image.bytes.data() + path.damage->il_offset;
    std::printf("%s Tick@1 -> Damage(%08X)@3 -> %s(%08X), 3 modes x 1001 inputs, 14 steps\n",
                variant, path.damage->token, path.leaf->name.c_str(), path.leaf->token);
    return {path.damage->token, path.leaf->token, Bytes(il, il + path.damage->il_size), image.mvid};
}

}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 2);
        const auto base = verify(argv[1], "BASE", 2, -2);
        const auto moved = verify(argv[1], "MOVE", 2, -2);
        const auto multiplied = verify(argv[1], "MULTIPLY", 3, -2);
        const auto rebound = verify(argv[1], "REBIND", 2, 8);
        CHECK(base.token != moved.token && base.target != moved.target);
        CHECK(base.damage_il != moved.damage_il && base.mvid != moved.mvid);
        CHECK(base.token == multiplied.token && base.target == multiplied.target);
        CHECK(base.damage_il != multiplied.damage_il && base.mvid != multiplied.mvid);
        CHECK(base.token == rebound.token && base.target == rebound.target);
        CHECK(base.damage_il == rebound.damage_il && base.mvid != rebound.mvid);
        return 0;
    } catch (const novaclr::metadata::ParseError& error) {
        std::fprintf(stderr, "file offset %zu: %s\n", error.offset, error.reason);
    } catch (const ir::Error& error) {
        std::fprintf(stderr, "%08X IL_%04X: %s\n", error.token, error.il_offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "binding test failed: %s\n", error.what());
    }
    return 1;
}
