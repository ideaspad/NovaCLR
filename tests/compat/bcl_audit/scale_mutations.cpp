// scale_mutations.exe <10.0.14 runtime> <decimal_scale.py output>
// Verify isolated copies of the two complete graphs. Never execute a mutated plan.
#include "metadata/field_data.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"

#include <algorithm>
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

struct Checks {
    explicit Checks(const Image& image) : core(image) {}

    const Image& core;
    std::set<const Method*> methods, services;
    std::set<LinkedField> fields;
    std::set<Kind> receivers;
    unsigned callers = 0, calls = 0, tables = 0, reads = 0, writes = 0, addresses = 0;
    unsigned rejected = 0, failures = 0;

    template<class Verify>
    void reject(const Function& fn, uint32_t il, const char* label, Verify verify_copy) {
        try {
            verify_copy();
            std::cerr << "accepted ";
        } catch (const ir::Error& error) {
            if (error.status == 3 && error.token == fn.method->token && error.il_offset == il) {
                ++rejected;
                return;
            }
            std::cerr << "got " << error.status << " at " << std::hex << error.token << "+" << error.il_offset
                      << std::dec << " (" << error.reason << "), expected rejection for ";
        }
        ++failures;
        std::cerr << label << " at " << fn.method->type << "::" << fn.method->name << " "
                  << std::hex << fn.method->token << "+" << il << std::dec << '\n';
    }

    template<class Change>
    void mutate(const LinkedFunction& body, uint32_t il, const char* label, Change change) {
        auto copy = body;
        change(copy);
        reject(body.function, il, label, [&] { verify_linked(copy); });
    }

    void signature(const LinkedFunction& body) {
        const auto& sig = body.function.signature;
        mutate(body, 0, "mismatched signature", [](auto& n) {
            n.slots.signature.instance = !n.slots.signature.instance;
        });
        if (sig.instance) {
            receivers.insert(body.receiver.kind);
            mutate(body, 0, "missing receiver", [](auto& n) { n.receiver = {}; });
            mutate(body, 0, "substituted receiver", [](auto& n) {
                n.receiver = {n.receiver.kind == Kind::DecimalAddress
                              ? Kind::LinkedU32SpanAddress : Kind::DecimalAddress};
            });
            mutate(body, 0, "receiver passed as a static argument", [](auto& n) {
                n.function.signature.instance = false;
                n.slots.signature = n.function.signature;
            });
        } else if (body.function.method->name == "Clamp") {
            mutate(body, 0, "static method with this", [](auto& n) { n.receiver = {Kind::DecimalAddress}; });
        }
        if (sig.result.kind == Kind::LinkedU32Reference || sig.result.kind == Kind::LinkedU32Span) {
            mutate(body, 0, "wrong result storage tag", [](auto& n) { n.slots.result = 0x09; });
            mutate(body, 0, "return frame address", [](auto& n) {
                n.function.signature.result = {Kind::LinkedU64Address};
                n.slots.signature = n.function.signature;
                n.slots.result = 0x10;
            });
        }
        for (size_t i = 0; i < sig.parameters.size(); ++i) {
            const auto kind = sig.parameters[i].kind;
            if (kind != Kind::LinkedU64Address && kind != Kind::DecimalAddress) continue;
            check(body.slots.parameters.at(i) == 0x10, "missing byref tag");
            mutate(body, 0, "byref as scalar", [&](auto& n) { n.slots.parameters[i] = 0x0b; });
            // Preserve the byref tag and change only the destination's authority.
            mutate(body, 0, "in/out address substitution", [&](auto& n) {
                n.function.signature.parameters[i] = {kind == Kind::LinkedU64Address
                                                       ? Kind::DecimalAddress : Kind::LinkedU64Address};
                n.slots.signature = n.function.signature;
            });
        }
    }

    void memory(const LinkedFunction& body, size_t pc) {
        const auto& code = body.function.code;
        const auto& ins = code[pc];
        if (ins.op == 0x12 || ins.op == 0xfe0d) { // ldloca.s / ldloca
            ++addresses;
            mutate(body, ins.il, "address outside frame", [&](auto& n) {
                n.function.code[pc].operand = static_cast<uint32_t>(n.function.locals.size());
            });
        }
        if (ins.op != 0x4b && ins.op != 0x55) return; // ldind.u4 / stind.i8
        mutate(body, ins.il, "volatile indirect access", [&](auto& n) { n.function.code[pc].is_volatile = true; });
        mutate(body, ins.il, "unaligned indirect access", [&](auto& n) { n.function.code[pc].alignment = 1; });
        if (ins.op == 0x4b) {
            ++reads;
            mutate(body, ins.il, "write through readonly table reference", [&](auto& n) {
                n.function.code[pc].op = 0x55;
            });
            mutate(body, ins.il, "table address to native integer", [&](auto& n) {
                n.function.code[pc].op = 0xe0; // conv.u
            });
            return;
        }
        ++writes;
        mutate(body, ins.il, "read from out destination", [&](auto& n) { n.function.code[pc].op = 0x4b; });
        // The software multiply is straight-line. Keep its stack balanced and
        // its original ret offset while omitting the only definite assignment.
        check(code.back().op == 0x2a, "missing software multiply return");
        mutate(body, code.back().il, "unassigned out at return", [&](auto& n) {
            auto& altered = n.function.code;
            auto pop = ins;
            pop.op = 0x26;
            altered[pc] = pop;
            altered.insert(altered.begin() + static_cast<std::ptrdiff_t>(pc), pop);
        });
    }

    void edge(const LinkedFunction& body, size_t pc, const LinkedEdge& binding) {
        const auto& ins = body.function.code[pc];
        const auto il = ins.il;
        const auto change = [&](const char* label, auto edit) {
            mutate(body, il, label, [&](auto& n) { edit(n.edges.at(il)); });
        };
        mutate(body, il, "missing edge", [&](auto& n) { n.edges.erase(il); });
        mutate(body, il, "changed IL operand", [&](auto& n) { n.function.code[pc].operand ^= 1u; });
        if (binding.target || binding.service) ++calls;
        if (binding.target) {
            check(binding.kind == LinkedKind::Call && !binding.service, "ambiguous managed call");
            change("wrong call target", [&](auto& e) { e.target = &body; });
            change("wrong receiver convention", [](auto& e) { e.signature.instance = !e.signature.instance; });
            if (binding.signature.instance) {
                auto other = *binding.target;
                other.receiver = {};
                change("callee without this", [&](auto& e) { e.target = &other; });
            }
            visit(*binding.target);
        } else if (binding.service) {
            services.insert(binding.service);
            change("missing service", [](auto& e) { e.service = nullptr; });
            change("wrong service MethodDef", [&](auto& e) { e.service = body.function.method; });
            if (binding.kind == LinkedKind::AddOffset || binding.kind == LinkedKind::CreateSpan) {
                change("wrong span service", [](auto& e) {
                    e.kind = e.kind == LinkedKind::AddOffset ? LinkedKind::CreateSpan : LinkedKind::AddOffset;
                });
                change("wrong span input provenance", [](auto& e) {
                    e.signature.parameters.at(0) = {Kind::LinkedU64Address};
                });
                change("span service returns writable address", [](auto& e) {
                    e.signature.result = {Kind::LinkedU64Address};
                });
            }
        } else if (binding.kind == LinkedKind::LoadField) {
            fields.insert(binding.field);
            change("wrong private field", [](auto& e) {
                switch (e.field) {
                case LinkedField::SpanReference: e.field = LinkedField::SpanLength; break;
                case LinkedField::SpanLength: e.field = LinkedField::SpanReference; break;
                case LinkedField::DecimalFlags: e.field = LinkedField::DecimalHigh; break;
                default: e.field = LinkedField::DecimalFlags; break;
                }
            });
            change("write instead of field read", [](auto& e) { e.kind = LinkedKind::StoreField; });
            change("field receiver substitution", [](auto& e) {
                auto& type = e.signature.parameters.at(0);
                type = {type.kind == Kind::LinkedU32SpanAddress ? Kind::DecimalAddress : Kind::LinkedU32SpanAddress};
            });
        } else if (binding.kind == LinkedKind::FieldToken) {
            ++tables;
            const auto& module = *body.module;
            check(!binding.data.empty() &&
                  binding.data == metadata::read_core_u32_data(module.pe, module.tables, ins.operand),
                  "static data differs from checked image");
            change("empty static storage", [](auto& e) { e.data.clear(); });
            change("truncated static storage", [](auto& e) { e.data.pop_back(); });
            change("extended static storage", [](auto& e) { e.data.push_back(0); });
            change("changed static word", [](auto& e) { e.data[e.data.size() / 2] ^= 1u; });
            change("field token as a service", [&](auto& e) { e.service = body.function.method; });
        }
    }

    void visit(const LinkedFunction& body) {
        const auto& fn = body.function;
        check(body.module && &body.module->image == &core && fn.origin == &core && fn.method,
              "foreign or incomplete Clamp method");
        verify_linked(body);
        if (!methods.insert(fn.method).second) return;
        signature(body);
        for (size_t pc = 0; pc < fn.code.size(); ++pc) {
            const auto found = body.edges.find(fn.code[pc].il);
            if (found != body.edges.end()) edge(body, pc, found->second);
            else memory(body, pc);
        }
        verify_linked(body);
    }

    void caller(const Module& module, const Plan& plan, const char* owner) {
        const auto& fn = plan.methods.at(plan.entry);
        verify(module, plan, fn);
        check(plan.linked_calls.size() == 1, "missing direct linked Clamp");
        const auto& entry = *plan.linked_calls.begin();
        const auto& root = entry.second->root();
        const auto& callee = root.function;
        check(callee.method && callee.method->type == owner && callee.method->name == "Clamp" &&
              callee.signature.result == Type{Kind::Decimal} &&
              callee.signature.parameters == std::vector<Type>(3, Type{Kind::Decimal}), "wrong Clamp overload");
        const auto site = std::find_if(fn.code.begin(), fn.code.end(), [&](const auto& ins) {
            return ins.op == 0x28 && ins.operand == entry.first;
        });
        check(site != fn.code.end(), "missing Clamp MemberRef");
        for (auto kind : {Kind::LinkedU64Address, Kind::LinkedU32Span, Kind::LinkedU32SpanAddress,
                          Kind::LinkedU32Reference}) {
            auto copy = plan;
            auto& sig = copy.calls.at(entry.first).signature;
            sig.parameters.at(0) = {kind};
            reject(fn, site->il, "internal argument at public call", [&] { verify(module, copy, fn); });
            sig = plan.calls.at(entry.first).signature;
            sig.result = {kind};
            reject(fn, site->il, "internal result at public call", [&] { verify(module, copy, fn); });
        }
        visit(root);
        verify(module, plan, fn);
        ++callers;
    }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        const Path runtime(argv[1]), cases(argv[2]);
        const auto facade = load(runtime / "System.Runtime.dll");
        const auto core = load(runtime / "System.Private.CoreLib.dll");
        const auto client = load(cases / "caller/bin/Release/net10.0/DecimalScale.dll");
        const Module module(client);
        ModuleIndex index;
        Checks checks(core);
        for (const auto& method : client.methods) {
            if (method.type != "Entry" || method.signature != "i32(i32)") continue;
            const bool math = method.name == "MathD10PosLWord0";
            if (!math && method.name != "decimalD10PosLWord0") continue;
            checks.caller(module, index.compile(client, method, {&client, &facade, &core}),
                          math ? "System.Math" : "System.Decimal");
        }
        std::cout << "callers=" << checks.callers << " methods=" << checks.methods.size()
                  << " calls=" << checks.calls << " services=" << checks.services.size()
                  << " fields=" << checks.fields.size() << " tables=" << checks.tables
                  << " ldloca=" << checks.addresses << " ldind.u4=" << checks.reads
                  << " stind.i8=" << checks.writes << " rejected=" << checks.rejected
                  << " failures=" << checks.failures << '\n';
        check(checks.callers == 2 && checks.methods.size() == 17 && checks.calls == 33 &&
              checks.services.size() == 7 && checks.tables == 1 && checks.addresses == 2 &&
              checks.reads == 1 && checks.writes == 1 &&
              checks.receivers == std::set<Kind>{Kind::DecimalAddress, Kind::LinkedU32SpanAddress} &&
              checks.fields == std::set<LinkedField>{LinkedField::DecimalFlags, LinkedField::DecimalHigh,
                  LinkedField::DecimalLow64, LinkedField::SpanLength, LinkedField::SpanReference},
              "incomplete 10.0.14 Clamp closure");
        check(!checks.failures, "incorrect mutation results");
        std::cout << "PASS original plans intact, mutations rejected at their original MethodDef and IL\n";
        return 0;
    } catch (const ir::Error& error) {
        std::cerr << error.status << " at " << std::hex << error.token << "+" << error.il_offset << " " << error.reason;
    } catch (const metadata::ParseError& error) {
        std::cerr << error.status << " " << error.reason;
    } catch (const std::exception& error) {
        std::cerr << error.what();
    }
    std::cerr << '\n';
    return 1;
}
