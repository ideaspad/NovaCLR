// TASK-054. Link once per generated package. Count the entered MethodDef on
// each frame independently of the requested mode and the numerical result.
#include "aot/bridge.h"
#include "bcl/net10/integer.h"
#include "vm/managed_calls.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr;
using metadata::Image;
using metadata::Method;

void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

Image load(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    require(stream.good(), path);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(stream), {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct Case {
    std::string group;
    uint32_t token, operand, target, arity;
    int32_t args[2], value;
};

// The fixture has at most one call. Count additional events even if there is
// no room to store them, so a duplicated frame or callback fails the check.
struct Receipt {
    const Method* entered[2]{};
    uint32_t compiled[2]{};
    uint32_t frames = 0, hits = 0, calls = 0, intrinsics = 0;
    uint32_t site = 0, operand = 0, callee = 0, operation = 0;
};

struct Witness : aot::Plan {
    using Plan::Plan;
    Receipt events;

    static Receipt& trace(void* user) {
        return static_cast<Witness*>(static_cast<aot::Trace*>(user))->events;
    }

    interp::Result invoke(const ir::Program& program, const Case& row) {
        events = {};
        auto opts = options();
        opts.on_enter = [](void* user, const Method& method, uint32_t) noexcept {
            auto& e = trace(user);
            if (e.frames < 2) e.entered[e.frames] = &method;
            ++e.frames;
        };
        on_aot = [](aot::Trace* user, uint32_t token) noexcept {
            auto& e = trace(user);
            if (e.frames && e.frames <= 2) e.compiled[e.frames - 1] = token;
            ++e.hits;
        };
        opts.on_call = [](void* user, const Method&, const ir::Instruction& ins, const Method& target) noexcept {
            auto& e = trace(user);
            ++e.calls;
            e.site = ins.il_offset;
            e.operand = ins.immediate;
            e.callee = target.token;
        };
        opts.on_safepoint = [](void* user, const Method&, const ir::Instruction& ins, uint32_t) noexcept {
            if (ins.op != ir::Op::Intrinsic) return;
            auto& e = trace(user);
            ++e.intrinsics;
            e.site = ins.il_offset;
            e.operand = ins.target;
            e.operation = ins.immediate;
        };
        return interp::execute(program, row.args, row.arity, opts);
    }
};

void exercise(const Image& image, const Image& core, const ir::Program& program, const std::vector<Case>& rows,
              const char* mode, const std::vector<uint32_t>& forced) {
    const auto& first = rows.front();
    const bool pop = first.group == "IntPopCount";
    const bool linked = first.group == "MathSign";
    const uint32_t child = pop ? 0 : first.target;
    require(program.linked == linked && program.functions.size() == (child ? 2u : 1u), "unexpected graph");
    Witness plan(image, program, aot::generated(), forced);
    size_t expected = 0;
    for (size_t i = 0; i < program.functions.size(); ++i) {
        const auto& function = program.functions.at(i);
        const auto token = i ? child : first.token;
        const auto& owner = i ? core : image;
        require(function.image == &owner && function.method == &owner.methods.at((token & 0xffffffu) - 1),
                "wrong frame definition");
        const bool interpret = std::find(forced.begin(), forced.end(), token) != forced.end();
        const auto reason = linked ? aot::Reason::Incompatible :
                            interpret ? aot::Reason::InterpreterRequested : aot::Reason::Compiled;
        require(plan.slots().at(i).reason == reason, "unexpected plan reason");
        expected += reason == aot::Reason::Compiled;
        for (const auto& ins : function.code) {
            require(pop || ins.op != ir::Op::Intrinsic, "unexpected native instruction");
        }
    }
    for (const auto& row : rows) {
        const auto answer = plan.invoke(program, row);
        const auto& e = plan.events;
        require(!answer.status && !answer.method && answer.value == row.value, "oracle mismatch");
        require(e.frames == program.functions.size() && e.hits == expected, "unexpected backend");
        for (size_t i = 0; i < e.frames; ++i) {
            const auto* method = program.functions.at(i).method;
            require(e.entered[i] == method, "frame identity mismatch");
            require(e.compiled[i] == (plan.slots().at(i).entry ? method->token : 0), "AOT callback mismatch");
        }
        require(e.calls == (child ? 1u : 0u) && e.callee == child, "wrong managed call");
        require(e.intrinsics == (pop ? 1u : 0u), "wrong intrinsic count");
        if (pop) require(e.operation == static_cast<uint32_t>(bcl::IntegerOp::PopCount), "wrong native ID");
        require(e.site == (row.operand ? row.arity : 0u) && e.operand == row.operand, "wrong IL operand");
        std::printf("%s\t%s\t%08X\t%d\t%d\t%d\t%llu\t%u\t%u\t%08X\t%08X\tIL_%04X\t%08X\t%08X\t%u\n",
            mode, row.group.c_str(), row.token, row.args[0], row.args[1], answer.value,
            static_cast<unsigned long long>(answer.steps), e.frames, e.hits, e.compiled[0], e.compiled[1],
            e.site, e.operand, e.callee, e.operation);
    }
}
}  // namespace

int main(int argc, char** argv) try {
    using namespace novaclr;
    require(argc == 5, "core facade compatibility oracle");
    const auto core = load(argv[1]), facade = load(argv[2]), app = load(argv[3]);
    const auto& package = aot::generated();
    const bool original = aot::compatible(package, core);
    require(original != aot::compatible(package, app), "package identity");
    require(package.methods.size() == (original ? 8u : 1u), "package size");
    std::ifstream oracle(argv[4]);
    std::map<std::string, std::vector<Case>> cases;
    Case row;
    while (oracle >> row.group >> std::hex >> row.token >> row.operand >> row.target >> std::dec
                  >> row.arity >> row.args[0] >> row.args[1] >> row.value) {
        cases[row.group].push_back(row);
    }
    require(oracle.eof() && cases.size() == 10, "bad oracle");
    std::cout << "mode\tgroup\troot\tx\ty\tobserved\tsteps\tframes\taot_hits\troot_aot\tchild_aot\t"
                 "site\toperand\tmanaged_target\tintrinsic_id\n";
    const auto& image = original ? core : app;
    for (const auto& [name, rows] : cases) {
        const bool linked = name == "MathSign";
        const bool from_core = !linked && name != "IntPopCount";
        if (original != from_core) continue;
        const auto token = rows.front().token;
        const auto& method = image.methods.at((token & 0xffffffu) - 1);
        if (linked) {
            vm::ManagedCalls calls({&app, &facade, &core});
            const auto graph = calls.compile(app, method);
            exercise(app, core, graph, rows, "linked", {});
            continue;
        }
        const auto graph = ir::compile(image, method);
        std::vector<uint32_t> all{token};
        if (original && rows.front().target) all.push_back(rows.front().target);
        exercise(image, core, graph, rows, "compiled", {});
        exercise(image, core, graph, rows, "interpreted", all);
        if (all.size() == 2) {
            exercise(image, core, graph, rows, "child_interpreted", {all.back()});
            exercise(image, core, graph, rows, "root_interpreted", {token});
        }
    }
    return 0;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << error.status << " metadata " << error.reason;
    return 2;
} catch (const novaclr::ir::Error& error) {
    std::cerr << error.status << " at " << std::hex << error.token << "+" << error.il_offset << " " << error.reason;
    return 3;
} catch (const std::exception& error) {
    std::cerr << error.what();
    return 4;
}
