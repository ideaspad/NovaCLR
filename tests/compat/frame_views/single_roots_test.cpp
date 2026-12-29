#include "metadata/image.h"
#include "vm/typed/frame_map.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

namespace typed = novaclr::vm::typed;
using typed::Kind;
using novaclr::ir::stack::Root;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

typed::Plan compile(const typed::Image& image, const char* method, const char* owner = "SingleRoots") {
    const typed::Method* entry = nullptr;
    check(novaclr::metadata::resolve_method(image, owner, method, "i32(i32)", entry) == 0 && entry,
          "missing method");
    return typed::compile(image, *entry);
}

uint32_t check_operand(const typed::Plan& plan, Kind expected, Root root,
                       std::string_view callee = "Collect") {
    const auto& fn = plan.methods.at(plan.entry);
    const auto& map = *fn.frame_map;
    for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto& ins = fn.code[pc];
        if (ins.op != 0x28) continue;
        const auto target = plan.methods.find(ins.operand);
        if (target == plan.methods.end() || target->second.method->name != callee) continue;
        const auto* point = map.point(pc);
        const auto base = map.layout.stack_begin();
        check(point && point->slots.size() >= base + 2, "missing suspended operand");
        for (size_t i = 0; i < base; ++i)
            check(point->slots[i].slot.root == Root::None, "fixture retained a local root");
        check(point->slots[base].type.kind == expected && point->slots[base].slot.root == root,
              "wrong suspended root");
        // A compound assignment also keeps the raw float payload on the stack.
        for (size_t i = base + 1; i < point->slots.size(); ++i)
            check(point->slots[i].slot.root == Root::None, "scanning a numeric operand");
        return pc;
    }
    throw std::runtime_error("collection helper not found");
}

void check_projection(const typed::Function& fn, Kind expected) {
    bool found = false;
    for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto* point = fn.frame_map->point(pc);
        if (!point) continue;
        for (const auto& var : point->slots) {
            if (var.type.kind != expected || !var.slot.initialized) continue;
            check(var.slot.root == Root::Aggregate &&
                  var.slot.root_layout == (0x80000000u | static_cast<uint32_t>(expected)),
                  "projection has no managed backing");
            found = true;
        }
    }
    check(found, "missing initialized view");
}

void check_closure(const typed::Function& fn) {
    check_projection(fn, Kind::SingleSpan);
    for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
        if (fn.code[pc].op != 0x6f) continue;
        const auto* point = fn.frame_map->point(pc);
        check(point != nullptr, "missing callback frame");
        bool holder = false, address = false;
        for (const auto& var : point->slots) {
            if (var.type.kind == Kind::Struct && var.slot.root == Root::Aggregate &&
                var.type.token && var.type.token == var.slot.root_layout) holder = true;
            if (var.type.kind == Kind::SingleAddress && var.slot.root == Root::Interior) address = true;
        }
        check(holder && address, "callback lost struct or interior operand");
        return;
    }
    throw std::runtime_error("missing delegate invocation");
}

void reject(const typed::Plan& plan, uint64_t budget, uint32_t depth, int status,
            uint32_t token = 0, uint32_t il = 0) {
    const int32_t input = 19;
    for (int attempt = 0; attempt < 2; ++attempt) {
        try {
            (void)typed::execute(plan, &input, 1, budget, depth);
            throw std::runtime_error("invalid map or insufficient budget accepted");
        } catch (const novaclr::ir::Error& error) {
            check(error.status == status, "unexpected refusal");
            if (token) check(error.token == token && error.il_offset == il, "wrong rejection site");
        }
    }
}

void check_limits(const typed::Plan& plan, Kind kind, Root root, int32_t expected) {
    const auto pc = check_operand(plan, kind, root);
    const auto& fn = plan.methods.at(plan.entry);
    const auto& call = fn.code.at(pc);
    const auto& callee = plan.methods.at(call.operand);
    // These methods and Collect are straight-line IL. The caller executes
    // exactly one managed call. GC.Collect itself is a runtime boundary.
    const auto count = fn.code.size() + callee.code.size();
    const int32_t input = 19;
    check(typed::execute(plan, &input, 1, count, 2) == expected, "exact limits rejected");
    reject(plan, pc + 1, 2, 7, callee.method->token);
    reject(plan, count - 1, 2, 7, fn.method->token, fn.code.back().il);
    reject(plan, count, 1, 7, fn.method->token, call.il);
    check(typed::execute(plan, &input, 1, count, 2) == expected, "failure poisoned the suspended frame");
    std::cout << "PASS " << fn.method->name << " instructions=" << count << " depth=2\n";
}

void check_filter_depth(const typed::Plan& plan, uint32_t depth, int32_t expected) {
    const auto& fn = plan.methods.at(plan.entry);
    for (const auto& call : fn.code) {
        if (call.op != 0x28) continue;
        const auto target = plan.methods.find(call.operand);
        if (target == plan.methods.end() || target->second.method->name != "MeasureFilter") continue;
        // First-pass search keeps every suspended frame below the new callee.
        const int32_t input = 19;
        check(typed::execute(plan, &input, 1, 1000000, depth) == expected, "wrong filter lifetime");
        reject(plan, 1000000, depth - 1, 7, fn.method->token, call.il);
        check(typed::execute(plan, &input, 1, 1000000, depth) == expected, "filter recovery failed");
        std::cout << "PASS " << fn.method->name << " filter depth=" << depth << '\n';
        return;
    }
    throw std::runtime_error("no filter call");
}

void closures(const typed::Image& image) {
    const auto plan = compile(image, "TwoClosures");
    std::vector<uint32_t> ids;
    for (const auto& item : plan.methods) {
        if (item.second.method->name == "GenericFrame") {
            check_closure(item.second);
            ids.push_back(item.first);
        }
    }
    check(ids.size() == 2, "two closures required");
    const auto& first = plan.methods.at(ids[0]);
    const auto& second = plan.methods.at(ids[1]);
    check(first.method == second.method && first.method_arguments != second.method_arguments,
          "expected two instantiations of one MethodDef");
    for (size_t i = 0; i < 2; ++i) {
        auto broken = plan;
        broken.methods.at(ids[i]).frame_map = plan.methods.at(ids[1 - i]).frame_map;
        reject(broken, 1000000, 64, 3, first.method->token);
    }
    const int32_t input = 19;
    const auto result = typed::execute(plan, &input, 1, 1000000, 64);
    reject(plan, 1, 64, 7);
    reject(plan, 1000000, 2, 7);
    check(typed::execute(plan, &input, 1, 1000000, 64) == result, "failure poisoned the next run");
}

void inspect(const typed::Image& image) {
    check_limits(compile(image, "ArrayOperand"), Kind::SingleArray, Root::Object, 73);
    check_limits(compile(image, "AddressOperand"), Kind::SingleAddress, Root::Interior, 12);
    check_limits(compile(image, "ReadOnlyOperand"), Kind::ReadOnlyArray, Root::Object, ~19);
    check_limits(compile(image, "MatrixOperand"), Kind::SystemArray, Root::Object, 19);
    const auto ro = compile(image, "ReadonlySlice");
    check_projection(ro.methods.at(ro.entry), Kind::ReadOnlySingleSpan);
    closures(image);
    const auto segment = compile(image, "SegmentAlive");
    const auto cursor = compile(image, "CursorAlive");
    check_projection(segment.methods.at(segment.entry), Kind::Segment);
    check_projection(cursor.methods.at(cursor.entry), Kind::SegmentEnumerator);
    const auto matrix = compile(image, "MatrixRelease", "SingleRootInspection");
    const auto plan = compile(image, "Release", "SingleRootInspection");
    const auto interrupted = compile(image, "Interrupted", "SingleRootInspection");
    check_operand(interrupted, Kind::SingleAddress, Root::Interior, "Fault");
    const auto views = compile(image, "InterruptedViews", "SingleRootInspection");
    check_filter_depth(interrupted, 3, 80);
    check_filter_depth(views, 4, 240);
    for (const int32_t input : {0, 7, -1, 32, -9}) {
        const auto bytes = typed::execute(plan, &input, 1, 1000000, 64);
        check(bytes == 4 * ((input & 31) + 1), "missing live array or surviving dead span");
        check(typed::execute(matrix, &input, 1, 1000000, 64) == bytes * 3,
              "missing live matrix or surviving dead descriptor");
        check(typed::execute(interrupted, &input, 1, 1000000, 64) == bytes,
              "incorrect interrupted stack lifetime");
        check(typed::execute(views, &input, 1, 1000000, 64) == bytes * 3,
              "incorrect segment or matrix lifetime across filter and finally");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "expected SingleRoots.dll");
        std::ifstream file(argv[1], std::ios::binary);
        const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
        check(!file.bad() && !bytes.empty() && bytes.size() <= UINT32_MAX, "invalid fixture DLL");
        inspect(novaclr::metadata::parse_image(bytes.data(), bytes.size()));
        std::cout << "PASS Single roots, closure identity, budgets, recovery and frame release\n";
        return 0;
    } catch (const novaclr::metadata::ParseError& error) {
        std::cerr << error.reason << '\n';
    } catch (const novaclr::ir::Error& error) {
        std::cerr << "status " << error.status << " method " << std::hex << error.token
                  << " IL_" << error.il_offset << ' ' << error.reason << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
