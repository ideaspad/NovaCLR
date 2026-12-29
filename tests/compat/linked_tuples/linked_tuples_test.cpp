#include "metadata/linked_generic.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr::metadata;

void check(bool valid) {
    if (!valid) throw std::runtime_error("tuple closure mismatch");
}

size_t add(AssemblyCatalog& catalog, const char* path, bool retain = true) {
    std::ifstream input(path, std::ios::binary);
    check(input.good());
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
    const PeView pe(bytes);
    const Tables tables(pe);
    return retain ? catalog.add_view(pe, tables) : catalog.add(pe, tables);
}

struct Readers {
    const AssemblyCatalog& catalog;
    bool allow_missing = false;
    std::map<size_t, MethodSignatureReader> readers{};

    static const MethodSignatureReader& read(void* user, size_t module) {
        auto& self = *static_cast<Readers*>(user);
        const auto& view = self.catalog.open(module);
        return self.readers.try_emplace(module, view.pe, view.tables).first->second;
    }
    static std::optional<ResolvedType> resolve(void* user, size_t module, uint32_t ref, std::string_view name) {
        const auto& catalog = static_cast<Readers*>(user)->catalog;
        const auto& view = catalog.open(module);
        if (!ref) return catalog.resolve(read_assembly_identity(view.pe, view.tables), name);
        if (static_cast<Readers*>(user)->allow_missing &&
            !catalog.has_simple_name(view.tables.string(view.tables.get(35, ref, 6)))) return std::nullopt;
        return catalog.resolve(module, ref, name);
    }
};

// Rebuild names from the source tokens and each projected node's module.
// Never use a caller RID as a TypeDef in the destination.
struct Shapes {
    const AssemblyCatalog& catalog;
    const ClosedMethodSpec& call;
    size_t caller;
    size_t nodes = 0;
    size_t names = 0;

    std::string describe(const TypeNode& node, bool declaring) {
        const auto index = nodes++;
        if (node.kind == ElementType::GenericInst) {
            check(node.children.size() >= 2);
            auto result = describe(node.children.front(), declaring) + "<";
            for (size_t i = 1; i < node.children.size(); ++i) {
                if (i > 1) result += ",";
                result += describe(node.children[i], declaring);
            }
            return result + ">";
        }
        check(node.kind == ElementType::ValueType && node.children.empty());
        auto module = caller;
        if (declaring) {
            const auto& origin = call.declaring_origins.at(names++);
            check(origin.node_index == index && origin.type_token == node.type_token);
            if (origin.module == ArgumentModule::Hierarchy) {
                check(origin.step + 1 < call.hierarchy.size());
                module = call.hierarchy.at(origin.step).module;
            } else {
                check(origin.module == ArgumentModule::Source);
            }
        }
        auto row = node.type_token & 0xffffffu;
        if (node.type_token >> 24 == 1) {
            const auto path = read_reference_path(catalog.open(module).tables, node.type_token);
            const auto resolved = catalog.resolve(module, path.assembly_ref, path.type);
            module = resolved.module;
            row = resolved.type_rid;
        } else {
            check(node.type_token >> 24 == 2);
        }
        const auto& t = catalog.open(module).tables;
        return std::string(t.string(t.get(32, 1, 7))) + "/" + std::string(t.string(t.get(2, row, 2))) +
               "." + std::string(t.string(t.get(2, row, 1)));
    }
};
}  // namespace

int main() try {
    AssemblyCatalog standalone;
    const auto caller = add(standalone, "TupleCaller.dll");
    const auto bridge = add(standalone, "TupleBridge.dll");
    const auto middle = add(standalone, "TupleMiddle.dll");
    const auto root = add(standalone, "TupleRoot.dll");
    add(standalone, "TupleShadow.dll");
    auto facade = standalone;
    add(facade, "oracle.txt.runtime");
    auto indexed = facade;
    add(indexed, "oracle.txt.core", false);
    auto complete = facade;
    add(complete, "oracle.txt.core");
    const auto& source = standalone.open(caller);
    const auto& target = standalone.open(bridge);
    Readers readers{complete};
    const MethodHierarchyResolver context{&readers, caller, bridge, Readers::read, Readers::resolve};
    Readers restricted{standalone};
    const MethodHierarchyResolver no_framework{&restricted, caller, bridge, Readers::read, Readers::resolve};
    Readers optional{standalone, true};
    const MethodHierarchyResolver unbound{&optional, caller, bridge, Readers::read, Readers::resolve};
    std::ifstream oracle("oracle.txt");
    std::set<uint32_t> tokens;
    std::set<std::string> sites;
    std::string site, first, second, argument;
    uint32_t token, method, owner = 0;
    size_t accepted = 0, denied = 0, missing = 0;
    while (oracle >> site) {
        check(static_cast<bool>(oracle >> token >> method));
        check(tokens.insert(token).second && sites.insert(site).second);
        if (method) check(static_cast<bool>(oracle >> owner >> first >> second >> argument));
        auto bind = [&](const AssemblyCatalog& catalog) {
            return close_method_hierarchy(source.pe, source.tables, token, target.pe, target.tables, {}, {}, catalog);
        };
        // A callback that reports an unbound framework still owns its
        // dependency edges. It must never enter the offline catalog model.
        for (int mode = 0; mode < 4; ++mode) {
            try {
                if (mode >= 2) close_method_hierarchy(token, {}, {}, mode == 2 ? no_framework : unbound);
                else bind(mode == 0 ? facade : indexed);
                throw std::runtime_error("missing framework view was accepted");
            } catch (const ParseError& error) {
                if (error.status != (mode == 3 ? 5 : 4) || !error.offset) {
                    std::cerr << site << " missing mode=" << mode << " status=" << error.status << " at="
                              << error.offset << " " << error.reason << '\n';
                    throw;
                }
                ++missing;
            }
        }
        for (int mode = 0; mode < 3; ++mode) {
            try {
                auto call = mode == 2 ? close_method_hierarchy(token, {}, {}, context) :
                            bind(mode == 0 ? standalone : complete);
                check(method && call.origin.token == token && call.method_token == method && call.declaring_type == owner);
                check(call.hierarchy.size() == 3 && call.hierarchy[0].module == bridge &&
                      call.hierarchy[1].module == middle && call.hierarchy[2].module == root);
                check(call.referenced_module == bridge && call.declaring_module == root && call.arguments_from_source);
                check(call.hierarchy_has_non_scalar && call.declaring_arguments.size() == 2 && call.arguments.size() == 1);
                Shapes shapes{complete, call, caller};
                check(shapes.describe(call.declaring_arguments[0], true) == first);
                check(shapes.describe(call.declaring_arguments[1], true) == second);
                check(shapes.names == call.declaring_origins.size());
                check(shapes.describe(call.arguments[0], false) == argument);
                ++accepted;
            } catch (const ParseError& error) {
                if (method || error.status != 5 || !error.offset) {
                    std::cerr << site << " mode=" << mode << " status=" << error.status << " at=" << error.offset
                              << " " << error.reason << '\n';
                    throw;
                }
                ++denied;
            }
        }
    }
    check(oracle.eof() && tokens.size() == 19 && accepted == 24 && denied == 33 && missing == 76);
    std::cout << "tuple projections=" << accepted << " denied=" << denied << " missing views=" << missing << '\n';
    return 0;
} catch (const ParseError& error) {
    std::cerr << "status=" << error.status << " offset=" << error.offset << " " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
