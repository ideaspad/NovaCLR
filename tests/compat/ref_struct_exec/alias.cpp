#include "../typed_frames/checks.h"

#include "metadata/image.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

namespace typed_frames {
namespace {

using typed::Function;
using typed::Kind;
using typed::Module;
using typed::Plan;

void expect_rejection(const Module& module, const Plan& plan, Function fn,
                      uint32_t il, std::string_view reason) {
    fn.frame_map.reset();
    try {
        typed::verify_frame(module, plan, fn);
        throw std::runtime_error("accepted invalid ref object local");
    } catch (const novaclr::ir::Error& error) {
        if (error.status != 3 || error.token != fn.method->token || error.il_offset != il ||
            !error.reason || error.reason != reason) throw;
    }
    const auto& original = plan.methods.at(fn.method->token);
    check(!fn.frame_map && original.frame_map && typed::verify_frame(module, plan, original),
          "failed verification damaged the original frame map");
}

void check_parameters(const typed::Image& image, const Module& module) {
    const typed::Method* entry = nullptr;
    check(novaclr::metadata::resolve_method(image, "RefCases", "DirectedBox", "i32(i32,i32)", entry) == 0 &&
          entry, "missing directed entry");
    const auto plan = typed::compile(image, *entry);
    const auto find = [&](std::string_view name) -> const Function& {
        for (const auto& item : plan.methods) {
            if (item.second.method->name == name) return item.second;
        }
        throw std::runtime_error("missing object reference method");
    };
    const auto& store = find("StoreBox");
    const auto& observe = find("ObserveBox");
    for (const auto* fn : {&store, &observe}) {
        unsigned collections = 0;
        for (uint32_t pc = 0; pc < fn->code.size(); ++pc) {
            if (!is_collection(plan, fn->code[pc])) continue;
            const auto& state = point(*fn->frame_map, pc, 0);
            const auto& parameter = slot(state, 0, Kind::StructReferenceAddress, StackKind::ByRef, Root::Interior);
            const bool output = fn == &store;
            check(parameter.slot.access == (output ? Access::Writable : Access::ReadOnly) &&
                  parameter.slot.lifetime == (output ? Lifetime::Frame : Lifetime::External),
                  "wrong directed argument at collection");
            ++collections;
        }
        check(collections == 1, "expected one collection in directed method");
    }

    auto fn = store;
    fn.code = {instruction(0, 0x02), instruction(1, 0x50), instruction(2, 0x26), instruction(3, 0x2a)};
    expect_rejection(module, plan, fn, 1, "read from unassigned out parameter");
    fn.code = {instruction(0, 0x2a)};
    expect_rejection(module, plan, fn, 0, "unassigned out parameter");
    fn = observe;
    fn.code = {instruction(0, 0x02), instruction(1, 0x14), instruction(2, 0x51),
               instruction(3, 0x16), instruction(4, 0x2a)};
    expect_rejection(module, plan, fn, 2, "readonly struct reference field");
    fn.code = {instruction(0, 0x02), instruction(1, 0x16), instruction(2, 0x16),
               instruction(3, 0x28, store.method->token), instruction(4, 0x16), instruction(5, 0x2a)};
    expect_rejection(module, plan, fn, 3, "readonly managed reference argument");

    uint32_t name = 0;
    for (const auto& item : plan.fields) {
        if (item.second.type.kind == Kind::String) name = item.first;
    }
    check(name != 0, "missing non-object reference field");
    const auto owner = plan.fields.at(name).owner;
    fn = plan.methods.at(plan.entry);
    fn.code = {instruction(0, 0x17), instruction(1, 0x8d, owner), instruction(2, 0x16),
               instruction(3, 0x8f, owner), instruction(4, 0x7c, name),
               instruction(5, 0x28, observe.method->token), instruction(6, 0x2a)};
    expect_rejection(module, plan, fn, 5, "operand type mismatch");
    std::cout << "ref object arguments: 2 GC maps, 5 rejections and recoveries\n";
}

void check_returns(const typed::Image& image, const Module& module) {
    const typed::Method* entry = nullptr;
    check(novaclr::metadata::resolve_method(image, "RefCases", "ReturnedAlias", "i32(i32,i32)", entry) == 0 &&
          entry, "missing returned alias entry");
    const auto plan = typed::compile(image, *entry);
    const auto& caller = plan.methods.at(plan.entry);
    const auto find = [&](std::string_view name) -> const Function& {
        for (const auto& item : plan.methods) {
            if (item.second.method->name == name) return item.second;
        }
        throw std::runtime_error("missing address return target");
    };
    const auto& copy = find("ThroughCopy");
    const auto& identity = find("BorrowBox");
    const auto& field = find("FieldBox");
    const auto& pick = find("PickBox");
    for (const auto* fn : {&copy, &identity, &field, &pick}) {
        const auto& result = fn->frame_map->layout.result;
        check(result.valid() && result.kind == StackKind::ByRef && result.root == Root::Interior &&
              result.lifetime == Lifetime::External && result.access == Access::Writable,
              "invalid field borrow result contract");
    }
    unsigned calls = 0;
    for (uint32_t i = 0; i < caller.code.size(); ++i) {
        const auto& ins = caller.code[i];
        if (ins.op != 0x28 || (ins.operand != copy.method->token && ins.operand != field.method->token)) continue;
        const auto* after = caller.frame_map->point(i + 1);
        check(after && after->slots.size() > caller.frame_map->layout.stack_begin(), "missing returned address");
        const auto& result = slot(*after, after->slots.size() - 1, Kind::StructReferenceAddress,
                                  StackKind::ByRef, Root::Interior);
        check(result.slot.lifetime == Lifetime::Frame && result.slot.access == Access::Writable,
              "returned alias outlived its caller's local");
        ++calls;
    }
    check(calls == 3, "missing direct or forwarded address call");
    uint32_t token = 0;
    for (const auto& ins : field.code) {
        if (ins.op == 0x7c) token = ins.operand;
    }
    check(token && plan.fields.at(token).type == typed::Type{Kind::Object}, "missing object field");
    const auto address = instruction(1, 0x7c, token);
    auto fn = copy;
    // An argument taken by value owns a fresh copy, even if the caller
    // supplied that same field as the separate ref argument.
    fn.code = {instruction(0, 0x0f, 1), address, instruction(2, 0x2a)};
    expect_rejection(module, plan, fn, 2, "escaping frame or readonly address");
    fn.code = {instruction(0, 0x0f, 1), address, instruction(2, 0x28, identity.method->token),
               instruction(3, 0x2a)};
    expect_rejection(module, plan, fn, 3, "escaping frame or readonly address");
    fn.code = {instruction(0, 0x04, 2), instruction(1, 0x2a)};
    expect_rejection(module, plan, fn, 1, "escaping frame or readonly address");
    fn.code = {instruction(0, 0x05, 3), address, instruction(2, 0x2a)};
    expect_rejection(module, plan, fn, 2, "escaping frame or readonly address");
    fn.code = {instruction(0, 0x14), instruction(1, 0x2a)};
    expect_rejection(module, plan, fn, 1, "operand type mismatch");
    fn.code = {instruction(0, 0x16), instruction(1, 0x2a)};
    expect_rejection(module, plan, fn, 1, "operand type mismatch");
    fn.locals = {copy.signature.parameters.at(1)};
    fn.code = {instruction(0, 0x03, 1), instruction(1, 0x0a), instruction(2, 0x12),
               instruction(3, 0x7c, token), instruction(4, 0x2a)};
    expect_rejection(module, plan, fn, 4, "escaping frame or readonly address");
    // One branch returns the borrowed argument and the other a local field.
    fn.code = {instruction(0, 0x03, 1), instruction(1, 0x0a), instruction(2, 0x02),
               instruction(3, 0x50), instruction(4, 0x2d, 0, 8), instruction(5, 0x12),
               instruction(6, 0x7c, token), instruction(7, 0x2b, 0, 9), instruction(8, 0x02),
               instruction(9, 0x2a)};
    expect_rejection(module, plan, fn, 9, "escaping frame or readonly address");
    std::cout << "ref object returns: 4 contracts, 3 local borrows, 8 rejections and recoveries\n";
}

void inspect(const typed::Image& image) {
    const typed::Method* entry = nullptr;
    check(novaclr::metadata::resolve_method(image, "RefCases", "BranchBoxJoin", "i32(i32,i32)", entry) == 0 &&
          entry, "missing alias entry");
    const Module module(image);
    const auto plan = typed::compile(image, *entry);
    const auto& body = plan.methods.at(plan.entry);
    const auto& map = *body.frame_map;
    uint32_t local = 0;
    while (local < body.locals.size() && body.locals[local].kind != Kind::StructReferenceAddress) ++local;
    check(local < body.locals.size(), "expected ref object local");
    const auto index = map.layout.argument_count + local;
    slot(point(map, 0, 0), index, Kind::StructReferenceAddress, StackKind::ByRef, Root::Interior, false);
    uint32_t field = 0;
    unsigned collections = 0;
    for (uint32_t pc = 0; pc < body.code.size(); ++pc) {
        const auto& ins = body.code[pc];
        if (ins.op == 0x7c && plan.fields.at(ins.operand).type == typed::Type{Kind::Object}) field = ins.operand;
        if (!is_collection(plan, ins)) continue;
        const auto* state = map.point(pc);
        check(state != nullptr, "missing collection frame");
        const auto& alias = slot(*state, index, Kind::StructReferenceAddress, StackKind::ByRef, Root::Interior);
        check(alias.slot.lifetime == Lifetime::Frame && alias.slot.access == Access::Writable,
              "lost local field lifetime or access at collection");
        ++collections;
    }
    check(field && collections == 2, "missing reference field or collections");

    auto fn = body;
    fn.code = {instruction(0, 0x11, local), instruction(1, 0x26), instruction(2, 0x16), instruction(3, 0x2a)};
    expect_rejection(module, plan, fn, 0, "use of uninitialized variable");
    fn.code = {instruction(0, 0x14), instruction(1, 0x13, local), instruction(2, 0x16), instruction(3, 0x2a)};
    expect_rejection(module, plan, fn, 1, "expected object field address");

    // A readonly array element makes its nested field readonly through a spill.
    const auto probe = [&](uint32_t token) {
        const auto owner = plan.fields.at(token).owner;
        auto copy = body;
        copy.frame_map.reset();
        copy.code = {instruction(0, 0x17), instruction(1, 0x8d, owner), instruction(2, 0x16),
                     instruction(3, 0x8f, owner), instruction(4, 0x7c, token), instruction(5, 0x13, local),
                     instruction(6, 0x11, local), instruction(7, 0x14), instruction(8, 0x51),
                     instruction(9, 0x16), instruction(10, 0x2a)};
        return copy;
    };
    fn = probe(field);
    check(typed::verify_frame(module, plan, fn) != nullptr, "writable field rejected");
    fn.code[3].read_only = true;
    expect_rejection(module, plan, fn, 8, "readonly struct reference field");
    // Only one branch assigns a valid field address. The other reaches the
    // same load without a borrow, even though the local is zero-initialized.
    fn = probe(field);
    for (auto& ins : fn.code) ins.il += 2;
    fn.code.insert(fn.code.begin(), {instruction(0, 0x02), instruction(1, 0x2d, 0, 8)});
    expect_rejection(module, plan, fn, 8, "use of uninitialized variable");
    uint32_t text = 0;
    for (const auto& item : plan.fields) {
        if (item.second.type.kind == Kind::String) text = item.first;
    }
    check(text != 0, "missing string field");
    expect_rejection(module, plan, probe(text), 5, "expected object field address");
    std::cout << "ref object local: 2 GC maps, 5 rejections and recoveries\n";
    check_parameters(image, module);
    check_returns(image, module);
}

}  // namespace
}  // namespace typed_frames

int main(int argc, char** argv) {
    try {
        typed_frames::check(argc == 2, "expected RefStruct.dll");
        std::ifstream file(argv[1], std::ios::binary);
        const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
        typed_frames::check(!file.bad() && !bytes.empty(), "missing alias fixture");
        typed_frames::inspect(novaclr::metadata::parse_image(bytes.data(), bytes.size()));
        return 0;
    } catch (const novaclr::ir::Error& error) {
        std::cerr << error.status << " method " << std::hex << error.token << " IL_" << error.il_offset
                  << ' ' << error.reason << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
