// Run after decimal_object.py with <runtime directory> <test output directory>.
#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {

using namespace novaclr;
using namespace novaclr::vm::typed;

void check(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}

Image load(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("missing " + path.string());
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(file), {});
    return metadata::parse_image(bytes.data(), bytes.size());
}

const Method& entry(const Image& client, const char* name) {
    for (const auto& method : client.methods) {
        if (method.type == "Entry" && method.name == name) return method;
    }
    throw std::runtime_error("missing DecimalObject entry");
}

void refuse_copy(const LinkedFunction& root, uint32_t il) {
    try {
        verify_linked(root);
    } catch (const ir::Error& e) {
        if (e.status == 3 && e.token == root.function.method->token && e.il_offset == il) return;
        throw;
    }
    throw std::runtime_error("accepted altered Decimal graph");
}

void exercise(const Image& client, const Image& facade, const Image& core, uint32_t rid, const char* name) {
    const auto& caller = entry(client, name);
    const auto& def = core.methods.at(rid - 1);
    const Module module(core);
    const auto& tables = module.tables;
    const auto local = def.local_signature & 0xffffffu;
    check((def.local_signature >> 24) == 17 && local && local <= tables.count(17), "missing local signature");
    const auto range = tables.blob(tables.get(17, local, 0));
    const std::vector<uint8_t> signature{7, 1, 0x11, 0x82, 4};
    check(range.size == signature.size() &&
          std::equal(signature.begin(), signature.end(), core.bytes.begin() + range.offset), "unexpected local");
    const auto test = rid == 0x3a1 ? 1u : 6u;
    const auto unbox = rid == 0x3a1 ? 9u : 25u;
    auto compile = [&](const Image& image, bool controls) {
        ModuleIndex index;
        const auto plan = index.compile(client, caller, {&client, &facade, &image});
        check(plan.linked_calls.size() == 1, "unexpected direct root count");
        const auto& root = plan.linked_calls.begin()->second->root();
        const auto owner = root.function.owner;
        check(root.function.method == &image.methods.at(rid - 1) && owner == 0x02000081 &&
              root.function.locals == std::vector<Type>{Type{Kind::Decimal}} &&
              root.scope.types.at(owner) == Type{Kind::Decimal}, "wrong Decimal projection");
        verify_linked(root);
        if (!controls) return;
        auto altered = root;
        altered.scope.types.at(owner) = {Kind::Object};
        refuse_copy(altered, test);
        for (const auto at : {test, unbox}) {
            auto copy = root;
            auto& code = copy.function.code;
            const auto ins = std::find_if(code.begin(), code.end(), [&](const auto& i) { return i.il == at; });
            check(ins != code.end() && ins->operand == owner, "missing type test or unbox");
            ++ins->operand;
            copy.scope.types.emplace(ins->operand, Type{Kind::Decimal});
            refuse_copy(copy, at);
        }
        verify_linked(root);
    };
    compile(core, true);
    const auto mutate = [&](size_t at, uint8_t old, uint8_t replacement) {
        auto data = core.bytes;
        check(data.at(at) == old, "operand drift");
        data[at] = replacement;
        const auto changed = metadata::parse_image(data.data(), data.size());
        try {
            compile(changed, false);
        } catch (const ir::Error& e) {
            if (e.token == caller.token && (e.status == 3 || e.status == 5)) return;
            throw;
        } catch (const metadata::ParseError& e) {
            if (e.status == 3 || e.status == 5) return;
            throw;
        }
        throw std::runtime_error("accepted altered Decimal type");
    };
    // Preserve a valid metadata encoding while changing the local's class,
    // local TypeDef, isinst owner or unbox.any owner independently.
    mutate(range.offset + 2, 0x11, 0x12);
    mutate(range.offset + 4, 4, 8);
    mutate(def.il_offset + test + 1, 0x81, 0x82);
    mutate(def.il_offset + unbox + 1, 0x81, 0x82);
    compile(core, false);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        const std::filesystem::path fx(argv[1]), cases(argv[2]);
        const auto facade = load(fx / "System.Runtime.dll");
        const auto core = load(fx / "System.Private.CoreLib.dll");
        const auto client = load(cases / "caller/bin/Release/net10.0/DecimalObject.dll");
        exercise(client, facade, core, 0x3a1, "EqualsWide");
        exercise(client, facade, core, 0x39e, "CompareToWide");
        std::cout << "PASS both receivers, six altered plans, eight altered images and restored originals\n";
        return 0;
    } catch (const ir::Error& e) {
        std::cerr << e.status << " " << e.reason << " " << std::hex << e.token << "+" << e.il_offset << '\n';
    } catch (const metadata::ParseError& e) {
        std::cerr << e.status << " " << e.reason << "\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
    }
    return 1;
}
