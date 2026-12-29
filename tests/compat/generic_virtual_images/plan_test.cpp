#include "vm/typed/frame_map.h"
#include "vm/typed/generic.h"
#include "vm/typed/instance_imports.h"
#include "vm/typed/module_index.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace typed = novaclr::vm::typed;
namespace metadata = novaclr::metadata;

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (0)

static metadata::Image load(const char* file) {
    std::ifstream input(file, std::ios::binary);
    CHECK(input);
    std::vector<uint8_t> data{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    CHECK(!data.empty() && data.size() <= UINT32_MAX);
    return metadata::parse_image(data.data(), data.size());
}

static bool derives(const typed::Plan& plan, uint32_t type, uint32_t parent) {
    for (size_t i = 0; i < 64 && type; ++i) {
        if (type == parent) return true;
        const auto it = plan.classes.find(type);
        if (it == plan.classes.end()) break;
        type = it->second.base;
    }
    return false;
}

using Methods = std::map<uint32_t, uint32_t>;

static void receivers(const typed::Plan& plan, const Methods& slots, uint32_t owner) {
    const auto& contract = plan.classes.at(owner);
    CHECK(owner >> 24 == 27 && contract.is_interface && contract.abstract && !contract.instance_supported);
    for (const auto& entry : plan.classes) {
        const auto& type = entry.second;
        const auto& interfaces = type.interfaces;
        CHECK(std::is_sorted(interfaces.begin(), interfaces.end()));
        const auto matches = std::binary_search(interfaces.begin(), interfaces.end(), owner);
        CHECK(bool(slots.count(entry.first)) == (matches && type.instance_supported && !type.abstract));
    }
    for (const auto& slot : slots) {
        CHECK(!plan.classes.at(slot.first).abstract);
        CHECK(derives(plan, slot.first, plan.methods.at(slot.second).owner));
    }
}

int main(int argc, char** argv) try {
    CHECK(argc == 5);
    auto client = load(argv[1]), base = load(argv[2]), twin = load(argv[3]);
    typed::Module local(client);
    typed::ModuleIndex index;
    std::ifstream cases(argv[4]);
    CHECK(cases);
    using typed::Kind;
    using typed::Type;
    std::set<uint32_t> references, class_refs, interface_refs;
    std::map<const metadata::Image*, uint32_t> scopes;
    std::map<uint32_t, unsigned> opcodes;
    size_t rows = 0, frames = 0, imported = 0, closures = 0, pairs = 0, swapped = 0, abstract = 0;
    std::string row;
    while (std::getline(cases, row)) {
        const auto end = row.find('\t', 10);
        CHECK(end != std::string::npos && row.substr(0, 10) == "RouterApp\t");
        const auto name = row.substr(10, end - 10);
        const auto entry = std::find_if(client.methods.begin(), client.methods.end(),
            [&](const auto& m) { return m.type == "RouterApp" && m.name == name; });
        CHECK(entry != client.methods.end());
        auto plan = index.compile(client, *entry, {&client, &base, &twin});
        auto reverse = index.compile(client, *entry, {&client, &twin, &base});
        CHECK(reverse.overrides == plan.overrides && plan.methods.size() == reverse.methods.size());
        ++rows;
        for (const auto& item : plan.methods) {
            const auto key = item.first;
            const auto& fn = item.second;
            const auto& other = reverse.methods.at(key);
            const auto* origin = fn.origin ? fn.origin : &client;
            CHECK(origin == &client || origin == &base || origin == &twin);
            CHECK(fn.method && fn.frame_map && fn.frame_map->belongs_to(*origin, fn));
            CHECK(fn.method == &origin->methods.at((fn.method->token & 0xffffffu) - 1));
            CHECK(!(fn.method->flags & 0x400u) && other.method == fn.method && other.origin == fn.origin);
            CHECK(other.method_arguments == fn.method_arguments);
            ++frames;
            if (fn.origin) {
                CHECK((key & 0xffffu) == (fn.method->token & 0xffffffu));
                CHECK(!fn.frame_map->belongs_to(client, fn) && !fn.frame_map->belongs_to(
                    origin == &base ? twin : base, fn));
                auto& scope = scopes[origin];
                if (!scope) scope = (key >> 16) & 0xffu;
                CHECK(scope && scope == ((key >> 16) & 0xffu));
                ++imported;
                if (fn.method_arguments.empty()) {
                    CHECK(key >> 24 == 0xe2);
                    continue;
                }
                CHECK(typed::imported_closed_method(key) && fn.method_arguments.size() == 1);
                CHECK(fn.method->calling_convention == 0x30 && fn.declaring_arguments.empty());
                auto copy = fn;
                auto& first = copy.method_arguments[0];
                const auto tag = key & 0xff000000u;
                CHECK(first == Type{tag == typed::imported_i4_method ? Kind::I32 : Kind::String});
                first = Type{first.kind == Kind::String ? Kind::I32 : Kind::String};
                CHECK(!fn.frame_map->belongs_to(*origin, copy));
                const auto sibling_key = key ^ typed::imported_i4_method ^ typed::imported_string_method;
                if (plan.methods.count(sibling_key)) {
                    const auto& sibling = plan.methods.at(sibling_key);
                    CHECK(sibling.origin == origin && sibling.method == fn.method);
                    CHECK(!fn.frame_map->belongs_to(*origin, sibling));
                    ++swapped;
                }
                ++closures;
                continue;
            }
            for (const auto& ins : fn.code) {
                if (ins.operand >> 24 != 43 || (ins.op != 0x28 && ins.op != 0x6f &&
                    ins.op != 0xfe06 && ins.op != 0xfe07)) continue;
                const auto spec = metadata::read_method_spec(local.pe, local.tables, ins.operand);
                CHECK(spec.method_token >> 24 == 10 && spec.arguments.size() == 1);
                const auto& call = plan.calls.at(ins.operand);
                const auto argument = typed::generic_argument_type(local, spec.arguments.front());
                CHECK(call.builtin == typed::Builtin::None && !call.specialization && call.id == ins.operand);
                CHECK(reverse.calls.at(ins.operand).method == call.method);
                references.insert(ins.operand);
                ++opcodes[ins.op];
                if (call.owner.token >> 24 == 27) {
                    CHECK(call.method >> 24 == 0xee);
                    CHECK((call.method & 0xffffffu) == (ins.operand & 0xffffffu));
                    CHECK(!plan.methods.count(call.method));
                    interface_refs.insert(ins.operand);
                    receivers(plan, plan.overrides.at(ins.operand), call.owner.token);
                } else {
                    CHECK(typed::imported_closed_method(call.method));
                    class_refs.insert(ins.operand);
                    if (!plan.methods.count(call.method)) {
                        CHECK(name == "Abstract");
                        ++abstract;
                    }
                }
                if (ins.op == 0xfe06 || ins.op == 0x28) {
                    CHECK(plan.methods.at(call.method).method_arguments == std::vector<Type>{argument});
                    continue;
                }
                const auto& slots = plan.overrides.at(ins.operand);
                CHECK(!slots.empty());
                for (const auto& slot : slots) {
                    const auto& target = plan.methods.at(slot.second);
                    CHECK(target.origin && typed::imported_closed_method(slot.second));
                    CHECK(target.method_arguments == std::vector<Type>{argument});
                    CHECK(derives(plan, slot.first, target.owner));
                    ++pairs;
                }
            }
        }
    }
    CHECK(rows == 34 && scopes.size() == 2 && scopes.at(&base) != scopes.at(&twin));
    CHECK(references.size() == 20 && references.size() == class_refs.size() + interface_refs.size());
    CHECK(swapped && abstract && opcodes.size() == 4 && pairs > references.size());
    std::printf("rows %zu frames %zu imported %zu generic %zu swapped %zu slots %zu abstract %zu\n",
        rows, frames, imported, closures, swapped, pairs, abstract);
    std::printf("specs %zu class %zu interface %zu call %u callvirt %u ldftn %u ldvirtftn %u\n",
        references.size(), class_refs.size(), interface_refs.size(), opcodes[0x28], opcodes[0x6f],
        opcodes[0xfe06], opcodes[0xfe07]);
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
}
