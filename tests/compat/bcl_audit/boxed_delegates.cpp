// Pass the .NET 10 runtime directory and the assembly with ConvertibleDelegateCases.
#include "vm/typed/delegates.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"
#include "vm/typed/strings.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;

Image load(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("missing " + path.string());
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(file), {});
    return metadata::parse_image(bytes.data(), bytes.size());
}

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template<class Action>
void reject(Action action, int status) {
    try {
        action();
    } catch (const ir::Error& error) {
        if (error.status != status) throw;
        return;
    }
    throw std::runtime_error("invalid delegate operation accepted");
}

const Method& find(const Image& app, std::string_view name) {
    for (const auto& m : app.methods) {
        if (m.type == "ConvertibleDelegateCases" && m.name == name && m.signature == "i32(i32)") return m;
    }
    throw std::runtime_error("missing delegate case");
}

void retained(const Image& app, const Image& facade, const Image& core) {
    StaticState state;
    const int32_t input = -14473;
    {
        ModuleIndex index;
        const auto save = index.compile(app, find(app, "Save"), {&app, &facade, &core});
        check(execute(save, &input, 1, 100000, 16, &state) == input, "delegate store failed");
    }
    // Drop both the previous plan and its index before rebinding the listener.
    ModuleIndex index;
    const auto restore = index.compile(app, find(app, "Restore"), {&app, &facade, &core});
    check(restore.linked_calls.empty(), "unexpected direct use of the boxed interface");
    const int32_t argument = 70;
    const auto read = [&](uint64_t fuel, uint32_t depth) {
        return execute(restore, &argument, 1, fuel, depth, &state);
    };
    const auto expected = input ^ argument;
    check(read(100000, 16) == expected, "lost retained receiver");
    reject([&] { read(1, 16); }, 7);
    reject([&] { read(100000, 1); }, 7);
    check(read(100000, 16) == expected, "lost receiver after budget fault");
}

void mutations(const Image& app, const Image& facade, const Image& core) {
    Module source(app);
    ModuleIndex index;
    const auto& method = find(app, "Identity");
    const auto plan = index.compile(app, method, {&app, &facade, &core});
    const auto& fn = plan.methods.at(plan.entry);
    const Instruction* slot = nullptr;
    for (const auto& op : fn.code) if (op.op == 0xfe07) slot = &op;
    check(slot && plan.linked_calls.at(slot->operand)->root().boxed_receiver(), "missing boxed slot");
    reject([&] {
        auto copy = plan;
        copy.calls.at(slot->operand).signature.parameters.front() = invariant_text_info;
        verify(source, copy, fn);
    }, 3);
    reject([&] {
        auto copy = fn;
        for (auto& op : copy.code) if (op.op == 0xfe07) op.op = 0x6f;
        verify(source, plan, copy);
    }, 3);
    reject([&] {
        auto copy = fn;
        for (auto& op : copy.code) if (op.op == 0xfe07) op.tail = true;
        verify(source, plan, copy);
    }, 3);

    // Rewrite the original MemberRef to ToBoolean. Both returns are I4 on
    // the evaluation stack, but the Func result must still be exactly Int32.
    const auto other = index.compile(app, find(app, "Invalid"), {&app, &facade, &core});
    uint32_t boolean = 0;
    for (const auto& item : other.linked_calls) {
        if (item.second->root().boxed_receiver() && item.second->root().slots.result == 2) boolean = item.first;
    }
    check(boolean != 0, "missing Boolean slot");
    std::vector<uint8_t> changed(app.bytes.begin(), app.bytes.end());
    const auto address = method.il_offset + slot->il + 2;
    for (unsigned i = 0; i != 4; ++i) changed.at(address + i) = static_cast<uint8_t>(boolean >> (8 * i));
    const auto wrong = metadata::parse_image(changed.data(), changed.size());
    reject([&] {
        ModuleIndex fresh;
        (void)fresh.compile(wrong, find(wrong, "Identity"), {&wrong, &facade, &core});
    }, 3);

    // Ordinary creation still cannot accept a raw MemberRef.
    Delegates delegates;
    try {
        (void)delegates.create(0x02000001u, {1, slot->operand});
        throw std::runtime_error("unverified MemberRef accepted");
    } catch (const DelegateError& error) {
        check(error.status == 6, "wrong delegate token status");
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        const std::filesystem::path fx(argv[1]);
        const auto app = load(argv[2]);
        const auto facade = load(fx / "System.Runtime.dll");
        const auto core = load(fx / "System.Private.CoreLib.dll");
        mutations(app, facade, core);
        std::cout << "PASS boxed delegate identity and signature guards\n";
        retained(app, facade, core);
        std::cout << "PASS retained receiver and budget recovery\n";
        return 0;
    } catch (const ir::Error& error) {
        std::cerr << error.status << " " << std::hex << error.token << "+" << error.il_offset << " " << error.reason;
    } catch (const metadata::ParseError& error) {
        std::cerr << error.status << " " << error.reason;
    } catch (const std::exception& error) {
        std::cerr << error.what();
    }
    return 1;
}
