#include "../typed_frames/checks.h"

#include "metadata/image.h"
#include "vm/typed/array_bind.h"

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
using typed::Plan;
using typed::Type;

uint32_t relay(const Plan& plan, const Function& entry, std::string_view name, uint32_t tag) {
    for (uint32_t pc = 0; pc < entry.code.size(); ++pc) {
        const auto& site = entry.code[pc];
        if (site.op != 0x28 || !plan.methods.count(site.operand)) continue;
        const auto& fn = plan.methods.at(site.operand);
        if (fn.method->name != name) continue;
        const Type expected{Kind::NativeAddress, tag};
        check(fn.signature.result == expected && fn.signature.parameters == std::vector<Type>{expected},
              "relay declaration lost signedness");
        check(pc && entry.code[pc - 1].op == 0x28, "missing address producer");
        const auto& address = plan.calls.at(entry.code[pc - 1].operand);
        check(address.builtin == typed::Builtin::ArrayExtension &&
              address.id == static_cast<uint32_t>(typed::ArrayOp::MatrixAddress) &&
              address.signature.result == expected, "wrong matrix address signature");
        return pc;
    }
    throw std::runtime_error("missing reference relay");
}

void check_borrow(const typed::FrameMap& map, uint32_t pc) {
    const auto* frame = map.point(pc);
    check(frame && frame->slots.size() > map.layout.stack_begin(), "missing address");
    const auto& borrow = slot(*frame, frame->slots.size() - 1, Kind::NativeAddress, StackKind::ByRef, Root::Interior);
    check(borrow.slot.access == Access::Writable && borrow.slot.lifetime == Lifetime::External,
          "matrix reference is invocation-owned");
}

Plan fixture_plan(const typed::Image& image, const char* name) {
    const typed::Method* entry = nullptr;
    check(novaclr::metadata::resolve_method(image, "ArrayCases", name, "i32(i32,i32)", entry) == 0 && entry,
          "missing struct array fixture");
    return typed::compile(image, *entry);
}

const Function& find_method(const Plan& plan, std::string_view name) {
    for (const auto& item : plan.methods) {
        if (item.second.method->name == name) return item.second;
    }
    throw std::runtime_error("missing field borrow callee");
}

void reject_field(const typed::Module& module, const Plan& plan, Function fn, uint32_t il, std::string_view reason) {
    const auto& original = plan.methods.at(fn.method->token);
    const auto published = original.frame_map;
    fn.frame_map.reset();
    try {
        typed::verify_frame(module, plan, fn);
        throw std::runtime_error("accepted invalid managed field reference");
    } catch (const novaclr::ir::Error& error) {
        if (error.status != 3 || error.token != fn.method->token || error.il_offset != il ||
            !error.reason || std::string_view(error.reason) != reason) throw;
    }
    check(!fn.frame_map && original.frame_map == published &&
          typed::verify_frame(module, plan, original) != nullptr, "field proof failed to recover");
}

void check_field_calls(const typed::Module& module, const Plan& plan, const std::vector<std::string_view>& names) {
    const auto& entry = plan.methods.at(plan.entry);
    for (size_t i = 0; i < names.size(); ++i) {
        const auto& method = find_method(plan, names[i]);
        const auto& other = find_method(plan, names[(i + 1) % names.size()]);
        const auto type = method.signature.parameters.at(0);
        check(type.kind == Kind::StructReferenceAddress && type != other.signature.parameters.at(0),
              "reference fields with distinct pointees share a signature");
        if (names.size() == 2) check((type.token >> 24) == 2, "missing local class token");
        uint32_t pc = 0;
        while (pc < entry.code.size() &&
               (entry.code[pc].op != 0x28 || entry.code[pc].operand != method.method->token)) ++pc;
        check(pc < entry.code.size(), "missing direct field call");
        const auto* state = entry.frame_map->point(pc);
        check(state && state->slots.size() >= entry.frame_map->layout.stack_begin() + 2, "missing field address");
        const auto& borrow = slot(*state, state->slots.size() - 2, Kind::StructReferenceAddress,
                                  StackKind::ByRef, Root::Interior);
        check(borrow.type == type && borrow.slot.access == Access::Writable &&
              borrow.slot.lifetime == Lifetime::External, "wrong field reference map");
        auto copy = entry;
        copy.code[pc].operand = other.method->token;
        reject_field(module, plan, copy, copy.code[pc].il, "operand type mismatch");
    }
}

void inspect_fields(const typed::Image& image) {
    const typed::Module module(image);
    check_field_calls(module, fixture_plan(image, "GridFieldTypes"), {"RewriteName", "RewriteValues", "RewriteOwner"});
    check_field_calls(module, fixture_plan(image, "GridFieldClasses"), {"AssignFirst", "AssignSecond"});

    const auto owners = fixture_plan(image, "GridOwnerAlias");
    auto move = find_method(owners, "MoveOwner");
    const auto& entry = point(*move.frame_map, 0, 0);
    for (uint32_t i = 0; i != 3; ++i) {
        const auto& arg = slot(entry, i, Kind::StructReferenceAddress, StackKind::ByRef, Root::Interior);
        check(arg.slot.access == (i ? Access::Writable : Access::ReadOnly) &&
              arg.slot.lifetime == (i == 2 ? Lifetime::Frame : Lifetime::External),
              "lost in/ref/out field direction");
    }
    move.code = {instruction(0, 0x04, 2), instruction(1, 0x50), instruction(2, 0x2a)};
    reject_field(module, owners, move, 1, "read from unassigned out parameter");
    move.code = {instruction(0, 0x16), instruction(1, 0x2a)};
    reject_field(module, owners, move, 1, "unassigned out parameter");
    move.code = {instruction(0, 0x02), instruction(1, 0x14), instruction(2, 0x51), instruction(3, 0x2a)};
    reject_field(module, owners, move, 2, "readonly struct reference field");

    const auto values = fixture_plan(image, "GridValueDirections");
    auto copy = find_method(values, "CopyPayload");
    const auto payload = copy.signature.parameters.at(0).token;
    const auto& start = point(*copy.frame_map, 0, 0);
    check(slot(start, 0, Kind::StructAddress, StackKind::ByRef, Root::Interior).slot.access == Access::ReadOnly &&
          slot(start, 1, Kind::StructAddress, StackKind::ByRef, Root::Interior).slot.lifetime == Lifetime::Frame,
          "missing directed value reference");
    copy.code = {instruction(0, 0x03, 1), instruction(1, 0x71, payload), instruction(2, 0x2a)};
    reject_field(module, values, copy, 1, "read from unassigned out parameter");
    copy.code = {instruction(0, 0x02), instruction(1, 0xfe15, payload), instruction(2, 0x2a)};
    reject_field(module, values, copy, 1, "write through readonly address");

    auto read = find_method(values, "ObservePayload");
    uint32_t field = 0;
    for (const auto& ins : read.code) if (ins.op == 0x7c) field = ins.operand;
    check(field && values.fields.at(field).type.kind == Kind::String, "missing field of in parameter");
    read.code = {instruction(0, 0x02), instruction(1, 0x7c, field), instruction(2, 0x14),
                 instruction(3, 0x51), instruction(4, 0x2a)};
    reject_field(module, values, read, 3, "readonly struct reference field");

    const auto roots = fixture_plan(image, "GridSoleFieldRoot");
    const auto& sole = roots.methods.at(roots.entry);
    uint32_t collections = 0;
    for (uint32_t pc = 0; pc < sole.code.size(); ++pc) {
        if (!is_collection(roots, sole.code[pc])) continue;
        const auto* state = sole.frame_map->point(pc);
        check(state != nullptr, "missing field-only collection map");
        bool held = false;
        for (const auto& item : state->slots) {
            if (!item.slot.initialized) continue;
            check(item.type.kind != Kind::Struct && item.type.kind != Kind::StructArray &&
                  item.type.kind != Kind::StructAddress, "fixture retained its parent value");
            if (item.type.kind == Kind::StructReferenceAddress) {
                check(item.slot.root == Root::Interior && item.slot.lifetime == Lifetime::External &&
                      item.slot.access == Access::Writable, "lost GC interior field root");
                held = true;
            }
        }
        check(held, "field is absent at collection");
        ++collections;
    }
    check(collections == 2, "expected two field-only collections");
    std::cout << "matrix reference fields roots=2 rejected=11 recovered=11" << '\n';
}

void inspect_erased(const typed::Image& image) {
    const typed::Module module(image);
    const auto plan = fixture_plan(image, "ErasedGridRecast");
    const auto& entry = plan.methods.at(plan.entry);
    const Function* restore = nullptr;
    for (const auto& item : plan.methods) {
        if (item.second.method->name == "RestoreGrid") restore = &item.second;
    }
    const Type erased{Kind::SystemArray};
    check(restore && restore->signature.parameters == std::vector<Type>{erased} &&
          typed::struct_matrix_rank(restore->signature.result) == 2, "missing checked matrix conversion");
    const auto expected = restore->signature.result;
    const auto published = restore->frame_map;
    check(published && restore->code.size() == 3 && restore->code[1].op == 0x74 &&
          plan.types.at(restore->code[1].operand) == expected && restore->code[2].op == 0x2a,
          "expected castclass before returning a typed matrix");
    const auto roots = [&](const typed::FrameMap& map) {
        const auto before = map.layout.stack_begin();
        const auto& cast = point(map, 1, 1);
        slot(cast, 0, Kind::SystemArray, StackKind::Reference, Root::Object);
        slot(cast, before, Kind::SystemArray, StackKind::Reference, Root::Object);
        const auto& value = slot(point(map, 2, 1), before, Kind::StructArray, StackKind::Reference, Root::Object);
        check(value.type == expected, "erased array lost its checked element or rank");
    };
    roots(*published);

    // Reuse real isinst targets from this plan. A checked conversion to
    // another vector, rank or element type cannot satisfy this return.
    uint32_t targets[4]{};
    for (const auto& site : entry.code) {
        if (site.op != 0x75) continue;
        const auto target = plan.types.at(site.operand);
        const auto rank = typed::struct_matrix_rank(target);
        if (target.kind != Kind::StructArray) continue;
        const auto same = typed::struct_element_token(target) == typed::struct_element_token(expected);
        if (same && !rank) targets[1] = site.operand;
        if (same && rank == 3) targets[2] = site.operand;
        if (!same && rank == 2) targets[3] = site.operand;
    }
    const auto& cast = restore->code[1];
    const auto& ret = restore->code[2];
    const auto offset = restore->method->il_offset + cast.il;
    check(ret.il == cast.il + 5 && image.bytes.at(offset) == 0x74, "unexpected cast encoding");
    const auto reject = [&](uint32_t il, std::string_view reason, const auto& probe) {
        try {
            probe();
            throw std::runtime_error("accepted an unchecked or incorrectly typed array return");
        } catch (const novaclr::ir::Error& error) {
            if (error.status != 3 || error.token != restore->method->token || error.il_offset != il ||
                !error.reason || std::string_view(error.reason) != reason) throw;
        }
        check(restore->frame_map == published, "negative probe changed a published frame map");
    };
    for (unsigned i = 0; i < 4; ++i) {
        // A changed plan alone must fail at castclass, before its result reaches ret.
        if (i) {
            check((targets[i] >> 24) == 0x1b, "missing alternate array TypeSpec");
            auto copy = *restore;
            copy.frame_map.reset();
            copy.code[1].operand = targets[i];
            reject(cast.il, "invalid cast source token", [&] { typed::verify_frame(module, plan, copy); });
            check(!copy.frame_map, "rejected cast published a frame map");
            copy.code[1] = cast;
            roots(*typed::verify_frame(module, plan, copy));
        }

        // Recompile a separate image so the TypeSpec and decoded operand agree.
        // Five nops replace the missing cast without moving the original ret.
        auto bytes = image.bytes;
        if (!i) bytes.at(offset) = 0;
        for (unsigned b = 0; b < 4; ++b) {
            bytes.at(offset + 1 + b) = static_cast<uint8_t>(targets[i] >> (8 * b));
        }
        const auto changed = novaclr::metadata::parse_image(bytes.data(), bytes.size());
        reject(ret.il, "operand type mismatch", [&] { fixture_plan(changed, "ErasedGridRecast"); });
        roots(*typed::verify_frame(module, plan, *restore));
    }
    std::cout << "erased matrix cast tokens rejected=3 recovered=3" << '\n';
    std::cout << "erased matrix returns rejected=4 recovered=4" << '\n';
}

void inspect(const typed::Image& image) {
    inspect_fields(image);
    inspect_erased(image);
    const typed::Module module(image);
    const typed::Method* method = nullptr;
    check(novaclr::metadata::resolve_method(image, "ArrayCases", "WideRefTypes", "i32(i32,i32)", method) == 0 && method,
          "missing wide reference fixture");
    const auto plan = typed::compile(image, *method);
    const auto& entry = plan.methods.at(plan.entry);
    const auto published = entry.frame_map;
    check(published != nullptr, "missing entry map");
    const uint32_t calls[] = {relay(plan, entry, "ForwardWide", 10), relay(plan, entry, "ForwardUnsigned", 11)};
    for (unsigned i = 0; i < 2; ++i) {
        const auto pc = calls[i];
        check_borrow(*published, pc);
        check_borrow(*published, pc + 1);
        // Change one call to the other reachable MethodDef in a verifier copy.
        // Both use I8 on the value stack, but their byref contracts differ.
        auto copy = entry;
        copy.frame_map.reset();
        auto& site = copy.code.at(pc);
        site.operand = entry.code.at(calls[1 - i]).operand;
        try {
            typed::verify_frame(module, plan, copy);
            throw std::runtime_error("accepted a wrong signedness byref");
        } catch (const novaclr::ir::Error& error) {
            if (error.status != 3 || error.token != plan.entry || error.il_offset != site.il ||
                !error.reason || std::string_view(error.reason) != "managed reference storage mismatch") throw;
        }
        check(entry.frame_map == published && !copy.frame_map, "negative probe changed a frame map");
        site.operand = entry.code.at(pc).operand;
        check_borrow(*typed::verify_frame(module, plan, copy), pc);
    }
    std::cout << "wide matrix refs=2 rejected=2 recovered=2" << '\n';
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
