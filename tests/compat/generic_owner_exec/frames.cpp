#include "metadata/image.h"
#include "novaclr.h"
#include "vm/typed/frame_map.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace novaclr;
using namespace vm::typed;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template<class F>
void invalid(F action) {
    try {
        action();
    } catch (const ir::Error& error) {
        if (error.status == 3) return;
        throw;
    }
    throw std::runtime_error("accepted a mismatched specialization");
}

Plan entry(const Image& image, const char* name) {
    const metadata::Method* method = nullptr;
    require(!metadata::resolve_method(image, "OwnerCases", name, "i32(i32)", method), "resolve entry");
    return compile(image, *method);
}

int32_t run(const Plan& plan, StaticState& state) {
    const int32_t input = 13;
    return execute(plan, &input, 1, 100000, 64, &state);
}

std::vector<Instruction*> calls(Function& fn) {
    std::vector<Instruction*> list;
    for (auto& ins : fn.code) if (ins.op == 0x28) list.push_back(&ins);
    return list;
}

void bindings(const Module& module) {
    StaticState state;
    auto direct = entry(module.image, "Marks");
    auto& root = direct.methods.at(direct.entry);
    auto sites = calls(root);
    require(sites.size() == 3 && sites[0]->operand == sites[1]->operand, "repeated MethodSpec");
    auto& a = direct.calls.at(sites.front()->operand);
    auto& b = direct.calls.at(sites.back()->operand);
    auto& left = direct.methods.at(a.specialization);
    auto& right = direct.methods.at(b.specialization);
    require(a.specialization != b.specialization && left.method == right.method &&
            left.method_arguments == right.declaring_arguments &&
            left.declaring_arguments == right.method_arguments &&
            left.method_arguments != right.method_arguments &&
            left.signature.parameters == right.signature.parameters &&
            left.signature.result == right.signature.result, "same-signature sibling instances");
    require(run(direct, state) == 58, "initial direct");
    std::swap(a.specialization, b.specialization);
    invalid([&] { verify(module, direct, root); });
    std::swap(a.specialization, b.specialization);
    std::swap(left.owner_instance, right.owner_instance);
    invalid([&] { verify(module, direct, root); });
    std::swap(left.owner_instance, right.owner_instance);
    std::swap(left.method_arguments, right.method_arguments);
    invalid([&] { verify(module, direct, root); });
    std::swap(left.method_arguments, right.method_arguments);
    verify(module, direct, root);
    require(run(direct, state) == 58, "direct recovery");

    auto projected = entry(module.image, "Flipped");
    sites = calls(projected.methods.at(projected.entry));
    require(sites.size() == 2, "two projected callers");
    auto& first = projected.methods.at(projected.calls.at(sites.front()->operand).specialization);
    auto& second = projected.methods.at(projected.calls.at(sites.back()->operand).specialization);
    const auto one = calls(first);
    const auto two = calls(second);
    require(first.method == second.method && one.size() == 1 && two.size() == 1 &&
            one[0]->il == two[0]->il && one[0]->operand != two[0]->operand &&
            (one[0]->operand >> 24) == 0xff && (two[0]->operand >> 24) == 0xff, "projected keys");
    std::swap(one[0]->operand, two[0]->operand);
    invalid([&] { verify(module, projected, first); });
    invalid([&] { verify(module, projected, second); });
    std::swap(one[0]->operand, two[0]->operand);
    verify(module, projected, first);
    verify(module, projected, second);
    require(run(projected, state) == -5, "projection recovery");
}

void inspect(const Module& module, const char* name, int32_t expected) {
    auto plan = entry(module.image, name);
    StaticState state;
    require(run(plan, state) == expected, "relay result");
    std::vector<Function*> siblings;
    for (auto& item : plan.methods) {
        auto& fn = item.second;
        if (fn.method->name != "Relay") continue;
        siblings.push_back(&fn);
        const auto& map = *fn.frame_map;
        const auto first = fn.signature.parameters.at(0);
        const auto second = fn.signature.parameters.at(1);
        const auto local = map.layout.argument_count;
        require(first != second && fn.signature.result == first && fn.locals.at(0) == first &&
                fn.declaring_arguments.at(0) == first && fn.method_arguments.at(0) == second &&
                local == 3 && map.layout.result.root == ir::stack::Root::Object &&
                map.belongs_to(module.image, fn), "relay declarations");
        const auto& slots = map.point(0)->slots;
        require(slots.at(0).type == first && slots.at(1).type == second &&
                slots.at(0).slot.root == ir::stack::Root::Object &&
                slots.at(1).slot.root == ir::stack::Root::Object, "argument roots");
        require(fn.handlers.size() == 1, "relay finally");
        const auto* handler = map.point(fn.handlers[0].handler);
        require(handler && handler->slots.at(local).type == first &&
                handler->slots.at(local).slot.root == ir::stack::Root::Object, "finally local root");

        // Change only the declaration, leaving the MethodDef and both sets
        // of generic arguments intact. Width and root kind cannot prove identity.
        const auto reject = [&](auto& field, auto replacement) {
            std::swap(field, replacement);
            require(!map.belongs_to(module.image, fn), "foreign declaration");
            invalid([&] { run(plan, state); });
            std::swap(field, replacement);
            require(map.belongs_to(module.image, fn) && run(plan, state) == expected, "frame recovery");
        };
        reject(fn.signature.parameters.at(0), second);
        reject(fn.signature.result, second);
        reject(fn.locals.at(0), second);
        auto tags = fn.storage;
        if (tags.empty()) tags.resize(fn.signature.parameters.size() + 1);
        tags[0] ^= 1;
        reject(fn.storage, tags);
    }
    require(siblings.size() == 2 && siblings[0]->method == siblings[1]->method, "recursive reuse");
    auto& a = *siblings[0];
    auto& b = *siblings[1];
    std::swap(a.frame_map, b.frame_map);
    require(!a.frame_map->belongs_to(module.image, a) && !b.frame_map->belongs_to(module.image, b),
            "sibling map");
    invalid([&] { run(plan, state); });
    std::swap(a.frame_map, b.frame_map);
    require(run(plan, state) == expected, "sibling recovery");
}

void clearing(const Module& module) {
    auto plan = entry(module.image, "VectorDefault");
    std::vector<Function*> functions;
    std::vector<Instruction*> sites;
    for (auto& item : plan.methods) {
        auto& fn = item.second;
        if (fn.method->name != "Clear") continue;
        for (auto& ins : fn.code) {
            if (ins.op != 0xfe15) continue;
            functions.push_back(&fn);
            sites.push_back(&ins);
        }
    }
    require(sites.size() == 2 && functions[0]->method == functions[1]->method &&
            plan.types.at(sites[0]->operand) != plan.types.at(sites[1]->operand), "initobj projections");
    std::swap(sites[0]->operand, sites[1]->operand);
    for (auto* fn : functions) invalid([&] { verify(module, plan, *fn); });
    std::swap(sites[0]->operand, sites[1]->operand);
    for (auto* fn : functions) verify(module, plan, *fn);
    StaticState state;
    require(run(plan, state) == 13, "initobj recovery");
}

// Replace one MethodSpec in a real PE by the sibling already present in
// the same body. Its parameters now disagree with the actual array stack.
void malformed(const Image& image, std::vector<uint8_t> bytes) {
    auto plan = entry(image, "VectorRelay");
    auto& root = plan.methods.at(plan.entry);
    auto sites = calls(root);
    require(sites.size() == 2 && sites[0]->operand != sites[1]->operand, "vector calls");
    const auto first = root.method->il_offset + sites[0]->il;
    const auto second = root.method->il_offset + sites[1]->il;
    require(bytes.at(first) == 0x28 && bytes.at(second) == 0x28 &&
            bytes.at(first + 4) == 0x2b && bytes.at(second + 4) == 0x2b, "vector MethodSpec");
    for (unsigned i = 1; i <= 4; ++i) bytes.at(first + i) = bytes.at(second + i);
    uint64_t context = 0, assembly = 0, bad = 0, good = 0;
    require(novaclr_create(NOVACLR_ABI_V1, &context) == 0, "context");
    require(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0 &&
            novaclr_resolve(context, assembly, "OwnerCases", "VectorRelay", "i32(i32)", &bad) == 0 &&
            novaclr_resolve(context, assembly, "OwnerCases", "MixedRelay", "i32(i32)", &good) == 0,
            "load malformed body");
    const int32_t inputs[] = {13, -6};
    int32_t outputs[] = {715, 716};
    require(novaclr_invoke_i32(context, bad, inputs, 1, outputs) == 3 &&
            novaclr_invoke_i32_batch(context, bad, inputs, 1, 2, outputs) == 3 &&
            outputs[0] == 715 && outputs[1] == 716, "invalid vector stack");
    require(novaclr_invoke_i32_batch(context, good, inputs, 1, 2, outputs) == 0 &&
            outputs[0] == 17 && outputs[1] == -2, "public recovery");
    require(novaclr_destroy(context) == 0, "destroy");
}

}  // namespace

int main(int argc, char** argv) try {
    require(argc == 2, "expected OwnerExec.dll");
    std::ifstream input(argv[1], std::ios::binary);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), {});
    const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    const novaclr::vm::typed::Module module(image);
    bindings(module);
    inspect(module, "ParcelRelay", 27);
    inspect(module, "VectorRelay", 46);
    inspect(module, "MixedRelay", 17);
    clearing(module);
    malformed(image, bytes);
    std::cout << "OwnerFrames bindings=5 declarations=24 siblings=3 initobj=2 public=2 recovery=ok\n";
    return 0;
} catch (const novaclr::ir::Error& e) {
    std::cerr << "owner frames status " << e.status << ' ' << e.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
