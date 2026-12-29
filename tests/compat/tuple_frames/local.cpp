#include "vm/typed/frame_map.h"
#include "vm/typed/generic.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>

namespace {

namespace md = novaclr::metadata;
using namespace novaclr::vm::typed;

void check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

Plan entry(const Image& image, std::string_view name) {
    for (const auto& method : image.methods) {
        if (method.type == "TupleGenericCases" && method.name == name) return compile(image, method);
    }
    throw std::runtime_error("missing tuple entry");
}

void reject_site(const Module& module, const Plan& plan, const Function& fn, uint32_t il) {
    try {
        verify(module, plan, fn);
    } catch (const novaclr::ir::Error& error) {
        check(error.status == 3 && error.token == fn.method->token && error.il_offset == il,
              "incorrect tuple diagnostic");
        return;
    }
    throw std::runtime_error("forged tuple site accepted");
}

void field_identity(const Module& module) {
    auto plan = entry(module.image, "Rebind");
    for (const auto& [key, fn] : plan.methods) {
        if (fn.method->name != "Set") continue;
        std::vector<Instruction> stores;
        for (const auto& ins : fn.code) if (ins.op == 0x7d) stores.push_back(ins);
        check(stores.size() == 2, "expected two field stores");
        auto& first = plan.calls.at(stores[0].operand);
        auto& last = plan.calls.at(stores[1].operand);
        check(first.method != last.method && first.signature.result == Type{Kind::I32} &&
              first.signature.result == last.signature.result && first.owner == last.owner,
              "field swap must preserve both slot widths and the owner");
        std::swap(first, last);
        reject_site(module, plan, fn, stores[0].il);
        std::swap(first, last);
        first.specialization = key;
        reject_site(module, plan, fn, stores[0].il);
        first.specialization = 0;
        verify(module, plan, fn);
        return;
    }
    throw std::runtime_error("missing closed Set body");
}

void method_identity(const Module& module) {
    auto plan = entry(module.image, "Argument");
    const auto& caller = plan.methods.at(plan.entry);
    for (const auto& ins : caller.code) {
        if (ins.op != 0x28) continue;
        const auto& call = plan.calls.at(ins.operand);
        if (!call.specialization) continue;
        auto& callee = plan.methods.at(call.specialization);
        check(callee.method->name == "Identity" && callee.method_arguments.size() == 1 &&
              callee.frame_map && callee.frame_map->belongs_to(module.image, callee), "missing closed Identity");
        auto& argument = callee.method_arguments.front();
        const auto saved = argument;
        const auto node = generic_argument_node(module, argument);
        check(node.children.size() == 3 && node.children[1].kind == md::ElementType::I4 &&
              node.children[2].kind == md::ElementType::I8, "lost tuple layout");
        argument = callee.signature.result;
        check(!callee.frame_map->belongs_to(module.image, callee), "layout accepted as a generic identity");
        reject_site(module, plan, caller, ins.il);
        argument = saved;
        verify(module, plan, caller);

        const md::ByteReader bytes(module.image.bytes, {caller.method->il_offset, caller.method->il_size});
        const auto token = bytes.read32(caller.method->il_offset + ins.il + 1);
        const auto spec = md::read_method_spec(module.pe, module.tables, token);
        const auto& fields = spec.arguments.at(0).children;
        check(node.children[0].type_token == fields.at(0).type_token, "lost tuple TypeRef");
        for (size_t index = 1; index <= 2; ++index) {
            auto changed = module.image.bytes;
            const auto offset = fields.at(index).file_offset;
            check(changed.at(offset) == static_cast<uint8_t>(fields.at(index).kind), "unexpected leaf tag");
            changed[offset] = static_cast<uint8_t>(index == 1 ? md::ElementType::U4 : md::ElementType::U8);
            const auto bad = md::parse_image(changed.data(), changed.size());
            try {
                close_method(Module(bad), token);
            } catch (const md::ParseError& error) {
                check(error.status == 5, "incorrect unsupported argument status");
                continue;
            }
            throw std::runtime_error("unsigned tuple accepted as signed");
        }
        check(close_method(module, token).arguments == callee.method_arguments, "failed to reopen original");
        return;
    }
    throw std::runtime_error("missing method argument");
}

}  // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "expected a compiled TupleGenericCases assembly");
    std::ifstream file(argv[1], std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
    check(!file.bad() && !bytes.empty(), "cannot read fixture");
    const auto image = md::parse_image(bytes.data(), bytes.size());
    const Module module(image);
    field_identity(module);
    method_identity(module);
    std::cout << "Local tuple fields, MethodSpec, frame map, unsigned leaves and recovery OK\n";
    return 0;
} catch (const novaclr::ir::Error& error) {
    std::cerr << error.reason << " status=" << error.status << " il=" << error.il_offset << '\n';
    return 1;
} catch (const md::ParseError& error) {
    std::cerr << error.reason << " status=" << error.status << " at=" << error.offset << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
