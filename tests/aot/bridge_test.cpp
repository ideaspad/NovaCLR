#include "aot/bridge.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string_view>

namespace {

using namespace novaclr;

void check(bool condition, int line) {
    if (!condition) {
        std::fprintf(stderr, "bridge_test.cpp:%d failed\n", line);
        std::exit(1);
    }
}

#define CHECK(condition) check((condition), __LINE__)

ir::Program compile_entry(const metadata::Image& image, const char* name) {
    const metadata::Method* entry = nullptr;
    CHECK(metadata::resolve_method(image, "Scalar", name, "i32(i32,i32)", entry) == 0);
    return ir::compile(image, *entry);
}

struct Run : aot::Plan {
    using Plan::Plan;
    uint32_t compiled = 0;
    uint32_t entered = 0;
    uint32_t effects = 0;
    uint32_t calls = 0;
    uint32_t call_polls = 0;
    uint32_t backedges = 0;
    uint32_t last_backedge = 0;

    interp::Result invoke(const ir::Program& program, const int32_t* args,
                          uint64_t budget = 1'000'000) {
        compiled = entered = effects = calls = 0;
        call_polls = backedges = last_backedge = 0;
        auto opts = options();
        opts.budget = budget;
        on_aot = [](aot::Trace* user, uint32_t token) noexcept {
            auto& run = *static_cast<Run*>(user);
            CHECK((token & 0xffffffu) < 32);
            const uint32_t bit = 1u << (token & 0xffffffu);
            CHECK(!(run.compiled & bit));
            run.compiled |= bit;
        };
        opts.on_enter = [](void* user, const metadata::Method& method, uint32_t depth) noexcept {
            auto& run = *static_cast<Run*>(static_cast<aot::Trace*>(user));
            CHECK(++run.entered == depth);
            if (method.name == "Divide") {
                ++run.effects;
            }
        };
        opts.on_safepoint = [](void* user, const metadata::Method& source,
                               const ir::Instruction& site, uint32_t depth) noexcept {
            auto& run = *static_cast<Run*>(static_cast<aot::Trace*>(user));
            if (site.op == ir::Op::Call) {
                CHECK(depth == run.calls + 1 && run.call_polls == run.calls);
                CHECK(source.name == (depth == 1 ? "Top" : "Scale"));
                ++run.call_polls;
            } else {
                CHECK(source.name == "Mix" && depth == 1);
                CHECK(site.op >= ir::Op::Br && site.op <= ir::Op::BltUn);
                run.last_backedge = site.il_offset;
                ++run.backedges;
            }
        };
        opts.on_call = [](void* user, const metadata::Method& caller,
                          const ir::Instruction& ins, const metadata::Method& callee) noexcept {
            auto& run = *static_cast<Run*>(static_cast<aot::Trace*>(user));
            CHECK(ins.immediate == callee.token);
            CHECK((caller.name == "Top" && callee.name == "Scale") ||
                  (caller.name == "Scale" && callee.name == "Divide"));
            ++run.calls;
            CHECK(run.call_polls == run.calls);
        };
        const auto result = interp::execute(program, args, 2, opts);
        CHECK(call_polls == calls);
        return result;
    }
};

void compare(const interp::Result& left, const interp::Result& right) {
    CHECK(left.status == right.status && left.value == right.value &&
          left.method == right.method && left.il_offset == right.il_offset &&
          left.steps == right.steps);
    if (left.status) {
        CHECK(left.reason && right.reason && !std::strcmp(left.reason, right.reason));
    }
}

void test_routes(const metadata::Image& image, const ir::Program& program) {
    const auto& package = aot::generated();
    CHECK(package.methods.size() == 4 && program.functions.size() == 3);
    const int32_t good[] = {10, 2};
    const int32_t fail[] = {10, 0};
    const int32_t overflow[] = {INT32_MIN, -1};
    for (uint32_t mask = 0; mask < 8; ++mask) {
        uint32_t expected = 0;
        std::vector<uint32_t> interpret;
        for (uint32_t i = 0; i < 3; ++i) {
            const uint32_t token = program.functions[i].method->token;
            if (mask & (1u << i)) {
                expected |= 1u << (token & 0xffffffu);
            } else {
                interpret.push_back(token);
            }
        }
        Run run(image, program, package, interpret);
        for (const auto* args : {good, fail, overflow}) {
            const auto result = run.invoke(program, args);
            compare(result, interp::execute(program, args, 2));
            CHECK(run.compiled == expected && run.entered == 3 &&
                  run.effects == 1 && run.calls == 2);
            if (args == good) {
                CHECK(result.status == 0 && result.value == 16);
            } else {
                CHECK(result.status == 6 && result.method->name == "Divide");
                CHECK(std::string_view(result.reason) == (args == fail
                    ? "System.DivideByZeroException" : "System.OverflowException"));
            }
        }
        const auto success = interp::execute(program, good, 2);
        for (uint64_t budget = 0; budget < success.steps; ++budget) {
            interp::Options reference;
            reference.budget = budget;
            auto result = run.invoke(program, good, budget);
            CHECK(result.status == 7 && run.effects <= 1);
            compare(result, interp::execute(program, good, 2, reference));
        }
        compare(success, run.invoke(program, good));
    }
}

void test_fallback(const metadata::Image& image, const ir::Program& program) {
    using aot::Reason;
    const auto& package = aot::generated();
    const int32_t args[] = {10, 2};
    // Top has only local MethodDef calls. Compile it through the linked
    // verifier without granting resolution of any external MemberRef.
    ir::Linker linker;
    linker.resolve = [](void*, const metadata::Image&, uint32_t,
                        const metadata::MemberIdentity&, const metadata::Image*&,
                        const metadata::Method*&) -> int32_t { return 4; };
    const auto linked = ir::compile_linked(image, *program.functions.front().method, linker);
    CHECK(linked.linked && linked.functions.size() == program.functions.size());
    Run single_image(image, linked, package);
    for (const auto& slot : single_image.slots()) {
        CHECK(slot.reason == Reason::Incompatible && slot.entry == nullptr);
    }
    const auto fallback = single_image.invoke(linked, args);
    compare(fallback, interp::execute(program, args, 2));
    CHECK(fallback.status == 0 && fallback.value == 16 && single_image.compiled == 0);
    CHECK(single_image.entered == 3 && single_image.calls == 2 && single_image.effects == 1);

    // The linked flag forms part of verified frame ownership in both directions.
    for (const auto* original : {&program, &linked}) {
        auto forged = *original;
        forged.linked = !forged.linked;
        Run invalid(image, forged, package);
        for (const auto& slot : invalid.slots()) {
            CHECK(slot.reason == Reason::Incompatible && slot.entry == nullptr);
        }
        const auto rejected = invalid.invoke(forged, args);
        CHECK(rejected.status == 6 && rejected.steps == 0 && rejected.reason &&
              std::string_view(rejected.reason) == "inconsistent verified frame");
        CHECK(!invalid.compiled && !invalid.entered && !invalid.calls && !invalid.effects);
    }

    auto changed = package;
    changed.methods.erase(changed.methods.begin() + 1);
    Run missing(image, program, changed);
    CHECK(missing.slots()[1].reason == Reason::Missing);
    CHECK(missing.invoke(program, args).value == 16);
    CHECK(missing.entered == 3 && missing.compiled == ((1u << 1) | (1u << 3)));

    changed = package;
    changed.methods.push_back(package.methods.front());
    CHECK(Run(image, program, changed).slots()[0].reason == Reason::Ambiguous);
    for (int fault = 0; fault < 12; ++fault) {
        changed = package;
        auto& first = changed.methods.front();
        switch (fault) {
        case 0: ++changed.pointer_bits; break;
        case 1: changed.sha256[0] ^= 1; break;
        case 2: ++changed.root_map_version; break;
        case 3: ++changed.return_version; break;
        case 4: ++changed.abi_version; break;
        case 5: ++changed.ir_version; break;
        case 6: changed.target = "other"; break;
        case 7: first.entry = nullptr; break;
        case 8: first.signature = "i32()"; break;
        case 9: ++first.parameter_count; break;
        case 10: ++first.register_count; break;
        case 11: ++first.code.front().il_offset; break;
        }
        Run run(image, program, changed);
        CHECK(run.slots().front().reason == Reason::Incompatible);
        CHECK(run.invoke(program, args).value == 16 && !(run.compiled & (1u << 1)));
        if (fault < 7) {
            CHECK(run.compiled == 0);
        }
    }
}

void test_mix(const metadata::Image& image) {
    const auto program = compile_entry(image, "Mix");
    Run run(image, program, aot::generated());
    Run interpreted(image, program, aot::generated(), {program.functions[0].method->token});
    for (const auto x : {INT32_MIN, -1, 0, 1, INT32_MAX}) {
        for (const auto count : {-1, 0, 1, 5, 32}) {
            const int32_t args[] = {x, count};
            const auto result = run.invoke(program, args);
            CHECK(result.status == 0 && run.compiled != 0 && run.entered == 1);
            compare(result, interp::execute(program, args, 2));
            compare(result, interpreted.invoke(program, args));
            CHECK(!interpreted.compiled && run.backedges == interpreted.backedges);
            CHECK(run.backedges == static_cast<uint32_t>(count > 0 ? count : 0));
            CHECK(run.last_backedge == interpreted.last_backedge);
            if (count <= 0) {
                CHECK(result.value == x);
            }
        }
    }
    const int32_t args[] = {7, 2};
    const auto total = run.invoke(program, args).steps;
    for (uint64_t budget = 0; budget < total; ++budget) {
        const auto result = run.invoke(program, args, budget);
        CHECK(result.status == 7 && run.compiled != 0);
        compare(result, interpreted.invoke(program, args, budget));
        CHECK(!interpreted.compiled && run.backedges == interpreted.backedges);
        CHECK(run.last_backedge == interpreted.last_backedge);
    }
}

}  // namespace

int main(int argc, char* argv[]) try {
    // Return normally for host input errors. Calling std::exit from a
    // Wasm frame can tear down the runtime before the JS bridge unwinds.
    if (argc != 2) {
        std::fprintf(stderr, "expected one input DLL\n");
        return 2;
    }
    std::ifstream file(argv[1], std::ios::binary);
    if (!file) {
        std::fprintf(stderr, "input: cannot open DLL\n");
        return 1;
    }
    std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const auto program = compile_entry(image, "Top");
    test_routes(image, program);
    test_fallback(image, program);
    test_mix(image);
    const auto& package = aot::generated();
    for (const auto& method : package.methods) {
        for (const auto& ins : method.code) {
            if (ins.op == ir::Op::Call) {
                std::printf("verified call %08x IL_%04x -> %08x via Frame::call\n",
                            method.token, ins.il_offset, ins.immediate);
            }
        }
    }
    std::printf("AOT %s PASS: 8 routes, exceptions, budgets, fallback, loop\n",
                package.target.c_str());
    return 0;
} catch (const metadata::ParseError& error) {
    std::fprintf(stderr, "metadata: %s\n", error.reason);
    return 1;
} catch (const ir::Error& error) {
    std::fprintf(stderr, "IR %08x IL_%04x: %s\n", error.token, error.il_offset, error.reason);
    return 1;
}
