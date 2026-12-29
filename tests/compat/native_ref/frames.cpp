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
using typed::Type;

constexpr Kind carrier = sizeof(void*) == 4 ? Kind::ByRef : Kind::NativeAddress;
constexpr Type declarations[] = {{carrier, 0x18}, {carrier, 0x19}, {Kind::ByRef},
                                 {Kind::NativeAddress, 0x0a}, {Kind::NativeAddress, 0x0b}};

std::vector<uint32_t> positions(const Function& fn, uint32_t op) {
    std::vector<uint32_t> result;
    for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
        if (fn.code[pc].op == op) result.push_back(pc);
    }
    return result;
}

void check_ref(const typed::FramePoint& frame, size_t index, Kind kind, Lifetime expected) {
    const auto& value = slot(frame, index, kind, StackKind::ByRef, Root::Interior);
    check(value.slot.access == Access::Writable && value.slot.lifetime == expected,
          "wrong lifetime or permissions for a managed reference");
}

void check_parameter(const Function& fn, Type declared) {
    check(fn.signature.parameters.size() == 1 && fn.signature.parameters[0] == declared,
          "lost reference declaration");
    check(fn.frame_map != nullptr, "missing callee map");
    const auto& entry = point(*fn.frame_map, 0, 0);
    check_ref(entry, 0, declared.kind, Lifetime::External);
    check(entry.slots.at(0).type == declared, "callee frame erased the declared pointee");
}

void reject_at(const Module& module, const Plan& plan, const Function& fn,
               uint32_t il, std::string_view reason) {
    const auto& original = plan.methods.at(fn.method->token);
    const auto published = original.frame_map;
    try {
        typed::verify_frame(module, plan, fn);
    } catch (const novaclr::ir::Error& error) {
        if (error.status != 3 || error.token != fn.method->token || error.il_offset != il ||
            !error.reason || reason != error.reason) {
            throw;
        }
        check(published && published == original.frame_map && !fn.frame_map, "failure changed a frame map");
        return;
    }
    throw std::runtime_error("invalid reference accepted");
}

// A copied declaration can borrow a real local signature from the same module.
// Keep its parameter and result types, and change only the decoded body.
void check_local_address(const Module& module, const Plan& plan, Function fn,
                         const Function& locals, uint32_t index, bool returns_ref) {
    auto method = *fn.method;
    method.local_count = locals.method->local_count;
    method.local_signature = locals.method->local_signature;
    method.init_locals = true;
    fn.method = &method;
    fn.locals = locals.locals;
    fn.frame_map.reset();
    if (returns_ref) {
        fn.code = {instruction(0, 0x12, index), instruction(2, 0x2a)};
        reject_at(module, plan, fn, 2, "escaping frame or readonly address");
        fn.code = {instruction(0, 0x02), instruction(1, 0x2a)};
    } else {
        fn.code = {instruction(0, 0x12, index), instruction(2, 0x10), instruction(4, 0x16), instruction(5, 0x2a)};
        reject_at(module, plan, fn, 2, "managed reference storage mismatch");
        fn.code = {instruction(0, 0x02), instruction(1, 0x10), instruction(3, 0x16), instruction(4, 0x2a)};
    }
    const auto recovered = typed::verify_frame(module, plan, fn);
    check_ref(point(*recovered, 1, 1), recovered->layout.stack_begin(),
              fn.signature.parameters[0].kind, Lifetime::External);
}

void check_paths(const Module& module, const Plan& plan, std::string_view name) {
    const auto& entry = plan.methods.at(plan.entry);
    const auto type = declarations[name.back() == 'U' ? 1 : 0];
    const auto& map = *entry.frame_map;
    const auto top = map.layout.stack_begin();
    if (name == "Alias" || name == "AliasU") {
        const auto slots = positions(entry, 0x12);
        check(slots.size() == 2 && entry.code[slots[0]].operand == entry.code[slots[1]].operand,
              "alias fixture did not reuse the same slot");
        const auto& args = point(map, positions(entry, 0x28).at(0), 2);
        check_ref(args, top, carrier, Lifetime::Frame);
        check_ref(args, top + 1, carrier, Lifetime::Frame);
    } else if (name == "Return" || name == "ReturnU") {
        const auto calls = positions(entry, 0x28);
        check(calls.size() == 2, "expected a borrow followed by a relay");
        const auto& borrow = plan.methods.at(entry.code[calls[0]].operand);
        check_parameter(borrow, type);
        check(borrow.signature.result == type, "ref return lost pointee type");
        check_ref(point(map, calls[1], 1), top, carrier, Lifetime::Frame);
        check_local_address(module, plan, borrow, entry, 0, true);
    } else {
        const bool argument = name == "Argument" || name == "ArgumentU";
        const bool field = name == "Field" || name == "FieldU";
        const auto& body = argument ? plan.methods.at(entry.code[positions(entry, 0x28).at(0)].operand) : entry;
        const auto slots = positions(body, argument ? 0x0f : field ? 0x7c : 0x12);
        check(slots.size() == 2 && body.code[slots[0]].operand != body.code[slots[1]].operand,
              "expected two distinct address sources");
        const auto call = positions(body, 0x28).at(0);
        check(body.code[positions(body, 0x2b).at(0)].target == call, "expected an address join at call");
        check_ref(point(*body.frame_map, call, 1), body.frame_map->layout.stack_begin(), carrier, Lifetime::Frame);
    }
    const Function* relay = nullptr;
    for (const auto& pair : plan.methods) {
        if (pair.second.method->name == "Relay") relay = &pair.second;
    }
    check(relay != nullptr, "missing relay");
    check_parameter(*relay, type);
    const auto forward = positions(*relay, 0x28).at(0);
    check_ref(point(*relay->frame_map, forward, 1), relay->frame_map->layout.stack_begin(),
              carrier, Lifetime::External);
    check_parameter(plan.methods.at(relay->code[forward].operand), type);
}

void check_overloads(const Module& module, const Plan& plan) {
    const auto& original = plan.methods.at(plan.entry);
    const auto calls = positions(original, 0x28);
    check(calls.size() == std::size(declarations), "unexpected overload count");
    unsigned rejected = 0;
    unsigned recovered = 0;
    for (size_t i = 0; i < calls.size(); ++i) {
        const auto& site = original.code[calls[i]];
        check_parameter(plan.methods.at(site.operand), declarations[i]);
        for (size_t j = 0; j < calls.size(); ++j) {
            if (i == j) continue;
            // Keep the original MethodDefs, local declarations and stack inputs.
            // Redirect only this call to another reachable overload, then restore it.
            auto fn = original;
            fn.frame_map.reset();
            auto& ins = fn.code[calls[i]];
            ins.operand = original.code[calls[j]].operand;
            const std::string_view reason = declarations[i].kind == declarations[j].kind
                ? "managed reference storage mismatch" : "operand type mismatch";
            reject_at(module, plan, fn, site.il, reason);
            ++rejected;
            ins.operand = site.operand;
            const auto map = typed::verify_frame(module, plan, fn);
            const size_t prior = i ? 1 : 0;
            check_ref(point(*map, calls[i], prior + 1), map->layout.stack_begin() + prior,
                      declarations[i].kind, Lifetime::Frame);
            ++recovered;
        }
    }
    for (uint32_t i = 0; i < 2; ++i) {
        const auto& native = plan.methods.at(original.code[calls[i]].operand);
        const auto& fixed = plan.methods.at(original.code[calls[sizeof(void*) == 4 ? 2 : i + 3]].operand);
        check_local_address(module, plan, native, fixed, 0, false);
        check_local_address(module, plan, fixed, original, i, false);
    }
    std::cout << "native_ref width=" << sizeof(void*) * 8 << " overloads=" << calls.size()
              << " rejected=" << rejected << " recovered=" << recovered << '\n';
}

void inspect(const typed::Image& image) {
    const Module module(image);
    for (const std::string_view name : {"Local", "LocalU", "Argument", "ArgumentU", "Field", "FieldU",
                                        "Alias", "AliasU", "Return", "ReturnU", "Identity"}) {
        const typed::Method* entry = nullptr;
        check(novaclr::metadata::resolve_method(image, "NativeRef", name, "i32(i32)", entry) == 0 && entry,
              "missing managed reference entry");
        const auto plan = typed::compile(image, *entry);
        if (name == "Identity") {
            check_overloads(module, plan);
        } else {
            check_paths(module, plan, name);
        }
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
