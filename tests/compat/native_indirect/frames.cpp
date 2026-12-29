#include "../typed_frames/checks.h"

#include "metadata/image.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string_view>
#include <vector>

namespace typed_frames {
namespace {

using typed::Function;
using typed::Kind;
using typed::Module;
using typed::Plan;

constexpr Kind width = sizeof(void*) == 4 ? Kind::I32 : Kind::I64;
constexpr Kind address_kind = sizeof(void*) == 4 ? Kind::ByRef : Kind::NativeAddress;

uint32_t unique_pc(const Function& fn, uint32_t op) {
    uint32_t result = UINT32_MAX;
    for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
        if (fn.code[pc].op != op) continue;
        check(result == UINT32_MAX, "repeated opcode in fixture");
        result = pc;
    }
    check(result != UINT32_MAX, "expected opcode missing");
    return result;
}

void check_address(const typed::FramePoint& frame, size_t index) {
    const auto& ref = slot(frame, index, address_kind, StackKind::ByRef, Root::Interior);
    check(ref.slot.lifetime == Lifetime::Frame && ref.slot.access == Access::Writable,
          "lost native address lifetime or access");
}

void check_body(const Plan& plan, const Function& fn, uint32_t address_op, bool direct, uint8_t element) {
    check(fn.frame_map != nullptr, "missing frame map");
    const auto& map = *fn.frame_map;
    const auto top = map.layout.stack_begin();
    const auto read = unique_pc(fn, 0x4d);
    const auto write = unique_pc(fn, 0xdf);
    check(read && read < write && fn.code[read - 1].op == 0x25, "expected dup, ldind.i, stind.i");
    if (!direct) {
        check(fn.code[unique_pc(fn, 0x2b)].target == read - 1, "branch did not join at dup");
    }
    uint32_t count = 0;
    for (const auto& ins : fn.code) {
        if (ins.op != address_op) continue;
        ++count;
        if (address_op == 0x7c) {
            check(plan.fields.at(ins.operand).storage_element == element, "field storage tag changed");
        }
    }
    check(count == (direct ? 1u : 2u), "unexpected address selection");
    check_address(point(map, read - 1, 1), top);
    check_address(point(map, read, 2), top);
    check_address(point(map, read, 2), top + 1);
    for (const auto pc : {read + 1, write}) {
        const auto& stack = point(map, pc, 2);
        check_address(stack, top);
        slot(stack, top + 1, width, StackKind::NativeInt, Root::None);
    }
    point(map, write + 1, 0);
}

void expect_error(const Module& module, const Plan& plan, const Function& fn,
                  uint32_t il, std::string_view reason) {
    const auto& published = plan.methods.at(plan.entry).frame_map;
    const auto before = published;
    try {
        typed::verify_frame(module, plan, fn);
    } catch (const novaclr::ir::Error& error) {
        if (error.status != 3 || error.token != fn.method->token || error.il_offset != il ||
            !error.reason || error.reason != reason) {
            throw;
        }
        check(before && published == before && !fn.frame_map, "failure changed a published map");
        return;
    }
    throw std::runtime_error("invalid native indirect instruction accepted");
}

void check_fixed(const Module& module, const Plan& plan) {
    const auto& source = plan.methods.at(plan.entry);
    // Keep both real local declarations and change just one decoded instruction.
    for (const uint32_t op : {0x4au, 0x54u, 0x4cu, 0x55u}) {
        auto fn = source;
        fn.frame_map.reset();
        auto& ins = fn.code[unique_pc(fn, op)];
        ins.op = op == 0x4a || op == 0x4c ? 0x4d : 0xdf;
        const bool same_width = (op == 0x4a || op == 0x54) == (sizeof(void*) == 4);
        expect_error(module, plan, fn, ins.il, same_width ? "native integer address required"
                                                        : "operand type mismatch");
    }
    check(typed::verify_frame(module, plan, source) != nullptr, "fixed-width recovery failed");
}

void check_initialization(const Module& module, const Plan& plan) {
    auto fn = plan.methods.at(plan.entry);
    auto method = *fn.method;
    method.init_locals = false;
    fn.method = &method;
    fn.frame_map.reset();
    fn.code = {instruction(0, 0x12), instruction(2, 0x4d), instruction(3, 0x69), instruction(4, 0x2a)};
    expect_error(module, plan, fn, 2, "read through uninitialized address");
    // A write through that same address must initialize its local.
    fn.code = {instruction(0, 0x12), instruction(2, 0x02), instruction(3, 0xd3), instruction(4, 0xdf),
               instruction(5, 0x06), instruction(6, 0x69), instruction(7, 0x2a)};
    const auto recovered = typed::verify_frame(module, plan, fn);
    slot(point(*recovered, 4, 0), 1, width, StackKind::NativeInt, Root::None);
}

void check_permissions(const Module& module, Plan plan) {
    auto fn = plan.methods.at(plan.entry);
    const auto token = plan.fields.begin()->first;
    fn.frame_map.reset();
    fn.code = {instruction(0, 0x12), instruction(2, 0x7c, token), instruction(7, 0x25),
               instruction(8, 0x4d), instruction(9, 0xdf), instruction(10, 0x16), instruction(11, 0x2a)};
    plan.fields.at(token).read_only = true;
    expect_error(module, plan, fn, 9, "readonly native integer address");
    plan.fields.at(token).read_only = false;
    check(typed::verify_frame(module, plan, fn) != nullptr, "writable field recovery failed");
}

void inspect(const typed::Image& image) {
    const Module module(image);
    for (const std::string_view name : {"Direct", "DirectU", "Local", "LocalU", "Argument",
                                        "ArgumentU", "Field", "FieldU", "Fixed"}) {
        const typed::Method* entry = nullptr;
        check(novaclr::metadata::resolve_method(image, "NativeIndirect", name, "i32(i32)", entry) == 0 && entry,
              "missing native indirect entry");
        const auto plan = typed::compile(image, *entry);
        if (name == "Fixed") {
            check_fixed(module, plan);
            continue;
        }
        const bool direct = name.front() == 'D';
        const bool argument = name.front() == 'A';
        const bool field = name.front() == 'F';
        const auto& caller = plan.methods.at(plan.entry);
        const auto& body = argument ? plan.methods.at(caller.code[unique_pc(caller, 0x28)].operand) : caller;
        check_body(plan, body, argument ? 0x0f : field ? 0x7c : 0x12, direct, name.back() == 'U' ? 0x19 : 0x18);
        if (name == "Direct") check_initialization(module, plan);
        if (name == "Field") check_permissions(module, plan);
    }
}

}  // namespace
}  // namespace typed_frames

int main(int argc, char** argv) {
    try {
        typed_frames::check(argc == 2, "expected fixture path");
        std::ifstream file(argv[1], std::ios::binary);
        const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
        typed_frames::check(!file.bad() && !bytes.empty(), "cannot read fixture");
        typed_frames::inspect(novaclr::metadata::parse_image(bytes.data(), bytes.size()));
        std::cout << "native_indirect width=" << sizeof(void*) * 8 << " methods=8 rejected=6 recovered=3\n";
        return 0;
    } catch (const novaclr::metadata::ParseError& error) {
        std::cerr << "metadata status " << error.status << " offset " << error.offset << ' ' << error.reason << '\n';
    } catch (const novaclr::ir::Error& error) {
        std::cerr << "typed status " << error.status << " method " << std::hex << error.token
                  << " IL_" << error.il_offset << ' ' << error.reason << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
