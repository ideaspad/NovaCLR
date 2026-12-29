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

const Function& find_method(const Plan& plan, std::string_view name) {
    for (const auto& item : plan.methods) {
        if (item.second.method->name == name) return item.second;
    }
    throw std::runtime_error("missing direction fixture method");
}

uint32_t call_pc(const Function& body, const Function& target) {
    for (uint32_t i = 0; i < body.code.size(); ++i) {
        const auto& ins = body.code[i];
        if (ins.op == 0x28 && ins.operand == target.method->token) return i;
    }
    throw std::runtime_error("missing direction fixture call");
}

void argument(const Function& fn, size_t index, Access access, Lifetime lifetime) {
    const auto& entry = point(*fn.frame_map, 0, 0);
    const auto type = fn.signature.parameters.at(index);
    const auto& actual = slot(entry, index, type.kind, StackKind::ByRef, Root::Interior);
    check(actual.type == type && actual.slot.access == access && actual.slot.lifetime == lifetime,
          "wrong argument direction, lifetime or storage identity");
}

struct Results {
    size_t rejected = 0;
    size_t recovered = 0;

    void verify(const Module& module, const Plan& plan, Function fn, uint32_t il,
                std::string_view reason, const Plan* altered = nullptr) {
        const auto& original = plan.methods.at(fn.method->token);
        const auto published = original.frame_map;
        fn.frame_map.reset();
        try {
            typed::verify_frame(module, altered ? *altered : plan, fn);
            throw std::runtime_error("invalid reference flow accepted");
        } catch (const novaclr::ir::Error& error) {
            if (error.status != 3 || error.token != fn.method->token || error.il_offset != il ||
                !error.reason || reason != error.reason) throw;
            ++rejected;
        }
        check(published && original.frame_map == published && !fn.frame_map, "failed check replaced published map");
        fn = original;
        fn.frame_map.reset();
        const auto restored = typed::verify_frame(module, plan, fn);
        check(restored && restored->point(0), "original body did not recover");
        ++recovered;
    }
};

void check_flow(const Module& module, const Plan& plan, Results& results) {
    const auto& root = plan.methods.at(plan.entry);
    const auto& seed = find_method(plan, "Seed");
    const auto& copy = find_method(plan, "Copy");
    const auto& relay = find_method(plan, "Relay");
    const auto& change = find_method(plan, "Change");
    const auto& read = find_method(plan, "Read");
    argument(seed, 0, Access::Writable, Lifetime::Frame);
    argument(copy, 0, Access::ReadOnly, Lifetime::External);
    argument(copy, 1, Access::Writable, Lifetime::Frame);
    argument(relay, 0, Access::ReadOnly, Lifetime::External);
    argument(relay, 1, Access::Writable, Lifetime::Frame);
    argument(relay, 2, Access::Writable, Lifetime::External);
    argument(change, 0, Access::Writable, Lifetime::External);
    argument(read, 0, Access::ReadOnly, Lifetime::External);

    const auto a = call_pc(root, seed);
    const auto b = call_pc(root, relay);
    const auto& map = *root.frame_map;
    check(!map.layout.init_locals && root.locals.size() == 2, "expected two uninitialized locals");
    for (size_t i = 0; i < 2; ++i) {
        const auto pc = i ? b : a;
        const auto& before = point(map, pc, i ? 3 : 2);
        const auto& after = point(map, pc + 1, 0);
        const auto& value = before.slots.at(map.layout.argument_count + i);
        const auto& assigned = after.slots.at(map.layout.argument_count + i);
        check(!value.slot.initialized && assigned.slot.initialized && value.type == assigned.type &&
              value.slot.kind == assigned.slot.kind, "out must initialize just the normal continuation");
    }

    auto fn = seed;
    fn.code = {instruction(0, 0x2a)};
    results.verify(module, plan, fn, 0, "unassigned out parameter");

    fn = copy;
    check(fn.code.size() == 5 && fn.code[1].op == 0x02 && fn.code[0].op == 0x03,
          "unexpected Copy body");
    fn.code[1] = instruction(1, 0x03, 1);
    results.verify(module, plan, fn, 2, "read from unassigned out parameter");
    fn = copy;
    fn.code[0] = instruction(0, 0x02);
    const auto store = fn.code[3].op;
    check(store == 0xdf || store == 0x55 || store == 0x54, "expected numeric store");
    results.verify(module, plan, fn, 3, store == 0xdf ? "readonly native integer address" :
                   store == 0x55 ? "readonly numeric address" : "write through readonly address");

    fn = relay;
    const auto forward = call_pc(fn, change);
    check(forward == 1 && fn.code[0].op == 0x04, "expected writable alias");
    fn.code[0] = instruction(0, 0x02);
    results.verify(module, plan, fn, fn.code[forward].il, "readonly managed reference argument");

    // Merely taking and discarding a slot address cannot initialize it.
    fn = root;
    fn.code = {instruction(0, 0x12), instruction(2, 0x26), instruction(3, 0x06), instruction(4, 0x2a)};
    results.verify(module, plan, fn, 3, "use of uninitialized variable");

    // An input cannot use the output of the very same call. The verifier
    // consumes the operands backwards and must defer its assignment credit.
    fn = root;
    check(b >= 3 && fn.code[b - 3].op == 0x12 && fn.code[b - 2].operand == 1, "expected in/out pair");
    fn.code[b - 3].operand = 1;
    results.verify(module, plan, fn, fn.code[b].il, "read through uninitialized address");
}

void check_readonly_fields(const Module& module, const Plan& plan, Results& results) {
    const auto& fn = plan.methods.at(plan.entry);
    for (const auto tag : {0x18u, 0x19u}) {
        unsigned checked = 0;
        for (const auto& ins : fn.code) {
            if (ins.op != 0x7c) continue;
            const auto field = module.field(ins.operand);
            if (field.storage_element != tag) continue;
            check(field.read_only && plan.fields.at(ins.operand).read_only, "expected initonly native field");
            // A writable projection of a readonly declaration is invalid at
            // ldflda, even if the next call accepts a readonly parameter.
            auto altered = plan;
            altered.fields.at(ins.operand).read_only = false;
            results.verify(module, plan, fn, ins.il, "invalid native field declaration", &altered);
            ++checked;
        }
        check(checked == 1, "expected one address for each native readonly field");
    }
}

void inspect(const typed::Image& image) {
    const Module module(image);
    Results results;
    for (const std::string_view name : {"Native", "Unsigned", "Int32", "Int64", "UInt64",
                                        "Branch", "CatchUnassigned", "ReadonlyFields"}) {
        const typed::Method* entry = nullptr;
        check(novaclr::metadata::resolve_method(image, "NativeDirection", name, "i32(i32)", entry) == 0 && entry,
              "missing direction entry");
        const auto plan = typed::compile(image, *entry);
        if (name == "ReadonlyFields") {
            check_readonly_fields(module, plan, results);
        } else if (name == "Branch") {
            auto fn = find_method(plan, "Either");
            // One branch still executes the original assignment.
            check(fn.code.at(2).op == 0x2f && fn.code.back().op == 0x2a, "expected signed branch");
            fn.code[2].target = static_cast<uint32_t>(fn.code.size() - 1);
            results.verify(module, plan, fn, fn.code.back().il, "unassigned out parameter");
        } else if (name == "CatchUnassigned") {
            auto fn = plan.methods.at(plan.entry);
            const auto pc = fn.handlers.at(0).handler + 1;
            const auto il = fn.code.at(pc).il;
            check(fn.code[pc].op == 0x02, "expected input load in catch");
            fn.code[pc] = instruction(il, 0x06);
            results.verify(module, plan, fn, il, "use of uninitialized variable");
        } else {
            check_flow(module, plan, results);
        }
    }
    check(results.rejected == 34 && results.recovered == 34, "missing direction check");
    std::cout << "native_direction width=" << sizeof(void*) * 8 << " rejected=" << results.rejected
              << " recovered=" << results.recovered << '\n';
}

}  // namespace
}  // namespace typed_frames

int main(int argc, char** argv) {
    try {
        typed_frames::check(argc == 2, "expected NativeDirection.dll");
        std::ifstream file(argv[1], std::ios::binary);
        const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
        typed_frames::check(!file.bad() && !bytes.empty(), "missing direction fixture");
        typed_frames::inspect(novaclr::metadata::parse_image(bytes.data(), bytes.size()));
        return 0;
    } catch (const novaclr::ir::Error& error) {
        std::cerr << "status " << error.status << " method " << std::hex << error.token
                  << " IL_" << error.il_offset << ' ' << error.reason << '\n';
    } catch (const novaclr::metadata::ParseError& error) {
        std::cerr << "metadata status " << error.status << " offset " << error.offset << ' ' << error.reason << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
