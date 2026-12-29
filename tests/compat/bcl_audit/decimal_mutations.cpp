// Run decimal_cases.py (the default three-operation corpus) before:
// decimal_mutations.exe <10.0.14 runtime directory> <decimal_cases output directory>
#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>

namespace {

using namespace novaclr;
using namespace novaclr::vm::typed;
using Path = std::filesystem::path;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

Image load(const Path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("missing " + path.string());
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(file), {});
    return metadata::parse_image(bytes.data(), bytes.size());
}

size_t instruction(const LinkedFunction& body, LinkedKind kind) {
    const auto& code = body.function.code;
    for (size_t i = 0; i < code.size(); ++i) {
        const auto it = body.edges.find(code[i].il);
        if (it != body.edges.end() && it->second.kind == kind) return i;
    }
    throw std::runtime_error("missing Decimal instruction");
}

struct Checks {
    const Image& core;
    std::set<const Method*> methods;
    unsigned callers = 0;
    unsigned rejected = 0;

    template<class Test>
    void negative(const char* name, const Function& function, uint32_t il, Test test) {
        try {
            test();
        } catch (const ir::Error& error) {
            if (error.status == 3 && error.token == function.method->token && error.il_offset == il) {
                ++rejected;
                return;
            }
            std::cerr << name << " expected status 3 at " << std::hex << function.method->token << "+" << il << '\n';
            throw;
        }
        throw std::runtime_error(std::string("accepted mutation: ") + name);
    }

    template<class Change>
    void mutate(const LinkedFunction& body, uint32_t il, const char* name, Change change) {
        auto copy = body;
        change(copy);
        negative(name, body.function, il, [&] { verify_linked(copy); });
    }

    void constructor(const LinkedFunction& body) {
        check(linked_value_ctor(body), "expected the private Decimal(in Decimal, int) constructor");
        const auto& code = body.function.code;
        const auto load_value = instruction(body, LinkedKind::LoadValue);
        const auto store_value = instruction(body, LinkedKind::StoreValue);
        const auto store_field = instruction(body, LinkedKind::StoreField);
        check(load_value >= 2 && store_field >= 2 && code.at(load_value - 2).op == 0x02 &&
              code.at(load_value - 1).op == 0x03 && code.at(store_field - 2).op == 0x02 &&
              code.back().op == 0x2a, "unexpected constructor IL");
        const auto receiver = load_value - 2;
        const auto source = load_value - 1;
        const auto set_arg = [](Instruction& ins, uint32_t index) {
            ins.op = 0x02 + index;
            ins.operand = index;
        };
        // Keep the same stack types. Only the write permission and origin change.
        mutate(body, code[store_value].il, "copy into readonly source", [&](auto& n) {
            set_arg(n.function.code[receiver], 1);
        });
        mutate(body, code[store_field].il, "store flags into readonly source", [&](auto& n) {
            set_arg(n.function.code[store_field - 2], 1);
        });
        mutate(body, code[load_value].il, "read uninitialized this", [&](auto& n) {
            set_arg(n.function.code[source], 0);
        });
        mutate(body, code[source].il, "substitute source address with this", [&](auto& n) {
            n.function.code[source].op = 0x10; // starg.s 1
        });
        mutate(body, code[receiver].il, "address of this", [&](auto& n) {
            n.function.code[receiver].op = 0x0f; // ldarga.s 0
        });
        mutate(body, code.back().il, "return without initializing this", [&](auto& n) {
            n.function.code = {code.back()};
        });
        mutate(body, 0, "static constructor substitution", [](auto& n) {
            n.function.signature.instance = n.slots.signature.instance = false;
        });
        mutate(body, 0, "pass source by value", [](auto& n) {
            n.function.signature.parameters.front() = {Kind::Decimal};
            n.slots.signature = n.function.signature;
            n.slots.parameters.front() = 0x11;
        });
    }

    void body(const LinkedFunction& node, const Module& client) {
        const auto& fn = node.function;
        check(node.module && &node.module->image == &core && fn.origin == &core, "foreign Decimal body");
        verify_linked(node);
        if (!methods.insert(fn.method).second) return;
        mutate(node, 0, "wrong module", [&](auto& n) { n.module = &client; });
        mutate(node, 0, "wrong signature", [](auto& n) {
            n.slots.signature.parameters.front() = {Kind::I32};
        });
        if (fn.signature.instance) {
            constructor(node);
        } else {
            mutate(node, 0, "external Decimal address", [](auto& n) {
                n.function.signature.parameters.front() = {Kind::DecimalAddress};
                n.slots.signature = n.function.signature;
                n.slots.parameters.front() = 0x10;
            });
        }
        for (const auto& item : node.edges) {
            const auto il = item.first;
            const auto& edge = item.second;
            mutate(node, il, "missing edge", [&](auto& n) { n.edges.erase(il); });
            mutate(node, il, "substituted operand", [&](auto& n) {
                for (auto& ins : n.function.code) if (ins.il == il) ins.operand ^= 1u;
            });
            mutate(node, il, "wrong stack type", [&](auto& n) {
                n.edges.at(il).signature.parameters.at(0) = {Kind::I64};
            });
            if (edge.kind == LinkedKind::LoadField || edge.kind == LinkedKind::StoreField) {
                check(edge.field == LinkedField::DecimalFlags, "unexpected Decimal field");
                mutate(node, il, "wrong private field", [&](auto& n) {
                    n.edges.at(il).field = LinkedField::None;
                });
            }
            if (edge.kind == LinkedKind::ValueCtor) {
                check(edge.target && linked_value_ctor(*edge.target), "missing private constructor");
                mutate(node, il, "wrong constructor", [&](auto& n) { n.edges.at(il).target = &node; });
                auto impostor = *edge.target;
                impostor.module = &client;
                mutate(node, il, "constructor from another image", [&](auto& n) {
                    n.edges.at(il).target = &impostor;
                });
                mutate(node, il, "explicit newobj receiver", [&](auto& n) {
                    n.edges.at(il).signature.instance = true;
                });
            }
            if (edge.target) body(*edge.target, client);
        }
        verify_linked(node);
    }

    void caller(const Module& module, const Plan& plan) {
        const auto& fn = plan.methods.at(plan.entry);
        verify(module, plan, fn);
        check(plan.linked_calls.size() == 1, "expected one direct Decimal call");
        const auto key = plan.linked_calls.begin()->first;
        const auto& root = plan.linked_calls.at(key)->root();
        const auto& method = *root.function.method;
        const bool math = fn.method->name.find("MathAbs") != std::string::npos;
        const bool copy_sign = fn.method->name.find("CopySign") != std::string::npos;
        check(method.type == (math ? "System.Math" : "System.Decimal") &&
              method.name == (copy_sign ? "CopySign" : "Abs") &&
              root.function.signature.result == Type{Kind::Decimal}, "wrong Decimal entry");
        check(root.edges.size() == (math ? 1u : copy_sign ? 3u : 2u), "missing Decimal edges");
        for (const auto& ins : fn.code) {
            if (ins.op != 0x28 || ins.operand != key) continue;
            auto altered = plan;
            altered.calls.at(key).signature.parameters.front() = {Kind::DecimalAddress};
            negative("byref MemberRef", fn, ins.il, [&] { verify(module, altered, fn); });
            body(root, module);
            ++callers;
            return;
        }
        throw std::runtime_error("missing Decimal call site");
    }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        const Path fx(argv[1]), cases(argv[2]);
        const auto facade = load(fx / "System.Runtime.dll");
        const auto core = load(fx / "System.Private.CoreLib.dll");
        const auto client = load(cases / "caller/bin/Release/net10.0/DecimalClient.dll");
        const Module module(client);
        ModuleIndex index;
        Checks checks{core, {}};
        for (const auto& method : client.methods) {
            if (method.type != "Entry" || method.name.rfind("Direct", 0) != 0 || method.signature != "i32(i32)")
                continue;
            checks.caller(module, index.compile(client, method, {&client, &facade, &core}));
        }
        check(checks.callers == 12 && checks.methods.size() == 4, "incomplete Decimal coverage");
        std::cout << "PASS " << checks.callers << " callers, " << checks.methods.size()
                  << " Decimal paths including the constructor, " << checks.rejected
                  << " rejected mutations with original method and IL\n";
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
