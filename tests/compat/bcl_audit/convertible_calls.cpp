// Pass a .NET 10 runtime directory and an assembly containing the boxed conversion cases.
#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"
#include "vm/typed/strings.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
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

size_t rejected = 0;
size_t conversions = 0;
size_t payloads = 0;
size_t local_checks = 0;
size_t source_checks = 0;
template<class Test>
void reject(uint32_t method, Test test) {
    try {
        test();
    } catch (const ir::Error& error) {
        if (error.token != method || (error.status != 3 && error.status != 5)) throw;
        ++rejected;
        return;
    }
    throw std::runtime_error("accepted inconsistent boxed call");
}

size_t check(const Module& source, const Plan& plan, const Function& fn, std::set<uint32_t>& bodies) {
    verify(source, plan, fn);
    size_t sites = 0;
    const bool numeric = fn.method->type == "ConvertibleNumericCases" || fn.method->type == "ConvertibleProviderCases";
    for (const auto& ins : fn.code) {
        if (numeric && ins.op == 0x8c) {
            reject(fn.method->token, [&] {
                auto copy = plan;
                auto& type = copy.types.at(ins.operand);
                // Same-width boxes still need the exact primitive TypeRef.
                if (type.kind == Kind::I64 || type.kind == Kind::U64)
                    type = {type.kind == Kind::I64 ? Kind::U64 : Kind::I64};
                else if (type.kind == Kind::F32 || type.kind == Kind::F64)
                    type = {type.kind == Kind::F32 ? Kind::I32 : Kind::I64};
                else
                    type = {type.kind == Kind::U32 ? Kind::I32 : Kind::U32};
                verify(source, copy, fn);
            });
            ++source_checks;
        }
        const auto binding = plan.linked_calls.find(ins.operand);
        if (ins.op != 0x6f || binding == plan.linked_calls.end()) continue;
        const auto& graph = *binding->second;
        if (!graph.root().boxed_receiver()) continue;
        ++sites;
        reject(fn.method->token, [&] {
            auto copy = plan;
            copy.calls.at(ins.operand).method ^= 1u;
            verify(source, copy, fn);
        });
        // Same storage kind, wrong interface. A forged projection cannot
        // make a TextInfo argument into a numeric format provider.
        reject(fn.method->token, [&] {
            auto copy = plan;
            copy.calls.at(ins.operand).signature.parameters.at(0) = invariant_text_info;
            verify(source, copy, fn);
        });
        if (graph.boxed_override(Kind::HalfBits) || graph.boxed_override(Kind::BoxIntPtr))
            throw std::runtime_error("unexpected boxed target");
        for (auto kind : {Kind::Boolean, Kind::Character, Kind::I32, Kind::I64, Kind::I8, Kind::U8,
                          Kind::I16, Kind::U16, Kind::U32, Kind::U64, Kind::F32, Kind::F64}) {
            if (!numeric && kind != Kind::Boolean && kind != Kind::Character &&
                kind != Kind::I32 && kind != Kind::I64) continue;
            const auto* body = graph.boxed_override(kind);
            if (!body || body->boxed_kind() != kind || !valid_linked_internal(*body) ||
                body->function.method->name != graph.root().function.method->name)
                throw std::runtime_error("missing shared interface implementation");
            const auto token = body->function.method->token;
            if (!bodies.insert(token).second) continue;
            verify_linked(*body);
            if (body->function.signature.parameters.at(0) != number_provider)
                throw std::runtime_error("missing provider identity");
            reject(token, [&] {
                auto copy = *body;
                copy.slots.signature.parameters.at(0) = copy.function.signature.parameters.at(0) = {Kind::Object};
                verify_linked(copy);
            });
            reject(token, [&] {
                auto copy = *body;
                copy.function.owner ^= 1u;
                verify_linked(copy);
            });
            for (const auto& pair : body->edges) {
                const auto* target = pair.second.target;
                if (!target || target->function.method->type != "System.Convert") continue;
                ++conversions;
                if (!target->function.locals.empty()) {
                    reject(token, [&] {
                        auto copy = *body;
                        auto wrong = *target;
                        wrong.function.locals.clear();
                        copy.edges.at(pair.first).target = &wrong;
                        verify_linked(copy);
                    });
                    ++local_checks;
                }
                reject(token, [&] {
                    auto copy = *body;
                    auto wrong = *target;
                    auto& tag = wrong.slots.parameters.at(0);
                    tag = tag == 3 ? 2 : 3;
                    copy.edges.at(pair.first).target = &wrong;
                    verify_linked(copy);
                });
            }
            const auto load = body->boxed_load();
            if (!load) continue;
            ++payloads;
            reject(token, [&] {
                auto copy = *body;
                for (auto& op : copy.function.code) {
                    if (op.op == load) op.op = load == 0x4a ? 0x49 : 0x4a;
                }
                verify_linked(copy);
            });
            reject(token, [&] {
                auto copy = *body;
                for (auto& op : copy.function.code) {
                    if (op.op == 0x02) op.op = 0x03;
                }
                verify_linked(copy);
            });
        }
    }
    return sites;
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        const std::filesystem::path fx(argv[1]);
        const auto core = load(fx / "System.Private.CoreLib.dll");
        const auto facade = load(fx / "System.Runtime.dll");
        const auto app = load(argv[2]);
        Module source(app);
        ModuleIndex index;
        std::set<uint32_t> bodies;
        size_t sites = 0;
        bool numeric = false;
        for (const auto& method : app.methods) {
            const bool matrix = method.type == "ConvertibleNumericCases" || method.type == "ConvertibleProviderCases";
            if ((!matrix && method.type != "ConvertibleCases") || method.signature != "i32(i32)") continue;
            numeric |= matrix;
            const auto plan = index.compile(app, method, {&app, &facade, &core});
            // A delegate may reach the interface in a private helper.
            for (const auto& pair : plan.methods) sites += check(source, plan, pair.second, bodies);
        }
        std::cout << sites << " interface sites, " << bodies.size() << " implementations, "
                  << conversions << " Convert calls, " << rejected << " rejected mutations\n";
        if (sites < 12 || rejected != 2 * (sites + bodies.size() + payloads) + conversions +
                                      local_checks + source_checks) return 1;
        if (numeric)
            return bodies.size() == 144 && payloads == 138 && conversions == 125 &&
                   local_checks == 2 && source_checks >= 12 ? 0 : 1;
        return bodies.size() == 12 && payloads == 11 && conversions == 8 ? 0 : 1;
    } catch (const ir::Error& error) {
        std::cerr << error.status << " " << std::hex << error.token << "+" << error.il_offset << " " << error.reason;
    } catch (const metadata::ParseError& error) {
        std::cerr << error.status << " " << error.reason;
    } catch (const std::exception& error) {
        std::cerr << error.what();
    }
    return 1;
}
