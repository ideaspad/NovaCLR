#include "metadata/assembly_refs.h"
#include "metadata/image.h"
#include "metadata/linked_generic.h"
#include "metadata/pe.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace novaclr::metadata;

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Image read_image(const char* path) {
    std::ifstream input(path, std::ios::binary);
    expect(input.good(), "cannot open fixture");
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
    return parse_image(bytes.data(), bytes.size());
}

std::string guid_hex(const std::array<uint8_t, 16>& guid) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    for (uint8_t byte : guid) {
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result;
}

TypeNode read_type(std::istream& input, unsigned depth = 0) {
    int32_t token = 0;
    bool value_type = false;
    uint32_t count = 0;
    expect(depth < 8 && (input >> token >> value_type >> count) && count <= 2, "invalid argument tree");
    TypeNode node;
    if (token == -1 || token == -2) {
        expect(count == 0 && value_type == (token == -1), "invalid primitive");
        node.kind = token == -1 ? ElementType::I4 : ElementType::String;
        return node;
    }
    expect(token > 0 && (token >> 24 == 1 || token >> 24 == 2), "expected TypeRef or TypeDef");
    node.kind = value_type ? ElementType::ValueType : ElementType::Class;
    node.type_token = static_cast<uint32_t>(token);
    if (!count) return node;

    TypeNode result;
    result.kind = ElementType::GenericInst;
    result.children.push_back(std::move(node));
    for (uint32_t i = 0; i < count; ++i) result.children.push_back(read_type(input, depth + 1));
    return result;
}

std::vector<TypeNode> read_args(std::istream& input) {
    uint32_t count = 0;
    expect((input >> count) && count <= 2, "invalid number of arguments");
    std::vector<TypeNode> args;
    for (uint32_t i = 0; i < count; ++i) args.push_back(read_type(input));
    return args;
}

void compare(const std::vector<TypeNode>& actual, const std::vector<TypeNode>& expected) {
    expect(actual.size() == expected.size(), "different argument count");
    for (size_t i = 0; i < actual.size(); ++i) {
        expect(actual[i].kind == expected[i].kind, "different argument kind");
        expect(actual[i].type_token == expected[i].type_token, "different argument token");
        compare(actual[i].children, expected[i].children);
    }
}

struct Counts {
    uint32_t accepted = 0;
    uint32_t source_arguments = 0;
    uint32_t rejected = 0;
    uint32_t recovered = 0;
};

uint32_t call_token(const ByteReader& bytes, const Method& site) {
    expect(site.il_size >= 6, "short call site");
    const auto offset = site.il_offset + site.il_size - 6;
    expect(bytes.read8(offset) == 0x28 && bytes.read8(offset + 5) == 0x2a, "missing direct call");
    return bytes.read32(offset + 1);
}

void input_key(std::vector<uint32_t>& key, const std::vector<TypeNode>& args) {
    key.push_back(static_cast<uint32_t>(args.size()));
    for (const auto& arg : args) {
        key.push_back(static_cast<uint32_t>(arg.kind));
        key.push_back(arg.type_token);
        input_key(key, arg.children);
    }
}

// Keep the framework contract identical in both catalogs. Only one has a
// readable view of the forwarded declarations in the selected CoreLib.
void add_framework(AssemblyCatalog& indexed, AssemblyCatalog& complete, const char* path, bool retain) {
    std::ifstream file(path, std::ios::binary);
    expect(file.good(), "cannot open framework image");
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
    const PeView pe(bytes);
    const Tables tables(pe);
    indexed.add(pe, tables);
    if (retain) complete.add_view(pe, tables);
    else complete.add(pe, tables);
}

void check_cases(const Image& caller, const Image& target, const char* path, bool alternate,
                 bool use_catalog, char* const* framework = nullptr, bool nested = false) {
    const PeView source(caller.bytes), destination(target.bytes);
    const Tables from(source), to(destination);
    AssemblyCatalog catalog;
    if (use_catalog) {
        catalog.add(source, from);
        catalog.add(destination, to);
    }
    AssemblyCatalog indexed, complete;
    std::set<std::string> checked_views;
    if (framework) {
        indexed = complete = catalog;
        add_framework(indexed, complete, framework[0], false);
        add_framework(indexed, complete, framework[1], true);
    }
    const auto* selection = nested ? &complete : use_catalog ? &catalog : nullptr;
    std::ifstream oracle(path);
    std::string line, source_guid, target_guid;
    expect(static_cast<bool>(std::getline(oracle, line)), "missing module identities");
    std::istringstream header(line);
    expect((header >> source_guid >> target_guid) && source_guid == guid_hex(caller.mvid) &&
           target_guid == guid_hex(target.mvid) && source_guid != target_guid, "wrong MVID");
    expect(!target.methods.empty(), "missing target method table");

    const ByteReader bytes(caller.bytes);
    std::map<std::string, uint32_t> sites;
    for (const auto& method : caller.methods) {
        const bool nested_site = method.type == "Contracts.Nested`1" || method.type == "Contracts.NestedCalls";
        if (nested ? nested_site : method.type == "Contracts.Concrete" || (!alternate &&
            (method.type == "Contracts.Variable" || method.type == "Contracts.Forward`1" ||
             method.type == "Contracts.Projection`1" || method.type == "Contracts.Collections" ||
             method.type == "Contracts.Maps"))) {
            expect(sites.emplace(method.type + "." + method.name, call_token(bytes, method)).second,
                   "duplicate fixture method");
        }
    }
    std::set<std::pair<std::string, std::vector<uint32_t>>> seen;
    Counts counts;
    ClosedMethodSpec good;
    std::vector<TypeNode> good_types, good_methods;
    uint32_t row = 0;
    while (std::getline(oracle, line)) {
        ++row;
        std::istringstream input(line);
        std::string site;
        uint32_t token = 0;
        bool expected = false;
        expect(static_cast<bool>(input >> site >> token), "missing site");
        const bool collection = site.rfind("Collections.", 0) == 0 || site.rfind("Maps.", 0) == 0;
        const auto types = read_args(input);
        const auto methods = read_args(input);
        const auto actual = sites.find("Contracts." + site);
        expect(actual != sites.end() && actual->second == token, "wrong caller site or IL token");
        // The result must never be part of the key. Repeating an input with
        // another expected result cannot supply coverage for a missing row.
        std::vector<uint32_t> key;
        input_key(key, types);
        input_key(key, methods);
        expect(seen.emplace(site, std::move(key)).second, "duplicate constraint input");
        expect(static_cast<bool>(input >> expected), "missing reflection outcome");
        try {
            const auto ref = read_linked_generic_ref(source, from, token);
            expect(read_assembly_ref(source, from, ref.assembly_ref) ==
                   "Target, Version=3.7.11.2, Culture=neutral, PublicKeyToken=null, Flags=0",
                   "wrong dependency identity");
            ClosedMethodSpec closed;
            try {
                closed = close_linked_method_spec(source, from, token, destination, to, types, methods, selection);
            } catch (const ParseError& error) {
                if (expected || error.status != 5) throw;
                if (collection || nested) {
                    expect(std::string_view(error.reason) == "generic type constraint failed",
                           "rejected before assignability");
                }
                expect((input >> std::ws).eof(), "trailing rejection data");
                ++counts.rejected;
                // A failed candidate must not poison the next lookup using the same views.
                expect(good.origin.token != 0, "missing recovery control");
                if (nested || site == "Projection`1.Lift") {
                    expect(good.origin.token == token, "missing same-site recovery control");
                }
                const auto retry = close_linked_method_spec(source, from, good.origin.token, destination, to,
                                                            good_types, good_methods, selection);
                expect(retry.method_token == good.method_token && retry.origin.mvid == caller.mvid &&
                       retry.target_mvid == target.mvid && retry.declaring_type == good.declaring_type &&
                       retry.arguments_from_source == good.arguments_from_source, "failed recovery identity");
                compare(retry.declaring_arguments, good.declaring_arguments);
                compare(retry.arguments, good.arguments);
                ++counts.recovered;
                continue;
            }
            expect(expected, "invalid instantiation accepted");
            uint32_t method = 0, owner = 0;
            bool from_source = false;
            expect(static_cast<bool>(input >> method >> owner >> from_source), "missing target identity");
            expect(closed.origin.token == token && closed.origin.mvid == caller.mvid, "wrong source identity");
            expect(closed.target_mvid == target.mvid && closed.target_assembly == target.assembly_identity,
                   "wrong target identity");
            expect(closed.method_token == method && closed.declaring_type == owner, "wrong target definition");
            expect(closed.arguments_from_source == from_source, "wrong argument scope");
            compare(closed.declaring_arguments, read_args(input));
            compare(closed.arguments, read_args(input));
            expect((input >> std::ws).eof(), "trailing accepted data");
            if (framework && (nested || collection) && checked_views.insert(site).second) {
                const auto bind = [&](const AssemblyCatalog& graph) {
                    return close_linked_method_spec(source, from, token, destination, to, types, methods, &graph);
                };
                try {
                    bind(indexed);
                    throw std::runtime_error("indexed definition accepted without a view");
                } catch (const ParseError& error) {
                    if (error.status != 4 || !error.offset) throw;
                }
                const auto actual_view = bind(complete);
                expect(actual_view.method_token == method && actual_view.declaring_type == owner &&
                       actual_view.arguments_from_source == from_source, "wrong framework binding");
                compare(actual_view.declaring_arguments, closed.declaring_arguments);
                compare(actual_view.arguments, closed.arguments);
            }
            if (from_source) {
                const Method* selected = &target.methods.front();
                uint32_t arity = 19;
                expect(validate_linked_i32(target, closed, selected, arity) == 5 &&
                       selected == &target.methods.front() && arity == 19, "unexpected i32 execution projection");
                ++counts.source_arguments;
            }
            // Each matrix starts with a valid pair. Replay its latest valid
            // arguments against the same MethodSpec after each rejection.
            if (nested || site == "Concrete.Direct" || site == "Projection`1.Lift") {
                good = closed;
                good_types = types;
                good_methods = methods;
            }
            ++counts.accepted;
        } catch (...) {
            std::cerr << "row=" << row << " input=" << line << '\n';
            throw;
        }
    }
    if (nested) {
        expect(oracle.eof() && checked_views.size() == 5 && counts.accepted == 13 &&
               counts.source_arguments == 6 && counts.rejected == 72 && counts.recovered == counts.rejected,
               "incomplete nested comparison");
        std::cout << "nested constraints accepted=13 caller_scoped=6 rejected=72 recovered=72 missing_views=5\n";
        return;
    }
    if (framework) {
        expect(checked_views.size() == 16, "incomplete framework binding checks");
        std::cout << "collection views missing=16 complete=16\n";
    }
    expect(oracle.eof() && counts.accepted == (alternate ? 9u : 203u) &&
           counts.rejected == (alternate ? 5u : 2145u) &&
           counts.source_arguments == (alternate ? 8u : 163u) &&
           counts.recovered == counts.rejected, "incomplete comparison");
    std::cout << (use_catalog ? "catalog " : "direct ") << "linked constraints accepted=" << counts.accepted
              << " caller_scoped=" << counts.source_arguments << " rejected=" << counts.rejected
              << " recovered=" << counts.recovered << '\n';
}
struct BoundModules {
    const AssemblyCatalog& shared;
    const AssemblyCatalog& local;
    size_t source_module;
    size_t target_module;
    uint32_t target_reference;
    bool split = false;

    static ResolvedType resolve(void* context, bool target_scope, uint32_t rid, std::string_view type) {
        const auto& selected = *static_cast<const BoundModules*>(context);
        if (!target_scope && selected.split && rid == selected.target_reference) {
            // This AssemblyRef is local to the consumer. Keep its definition
            // distinct even though the supplying DLL is byte-for-byte equal.
            const auto result = selected.local.resolve(selected.source_module, rid, type);
            return {result.module * 2 + 1, result.type_rid};
        }
        const auto source = target_scope ? selected.target_module : selected.source_module;
        const auto result = selected.shared.resolve(source, rid, type);
        return {result.module * 2, result.type_rid};
    }
};

void check_scopes(const Image& caller, const Image& bridge, const Image& target, const Image& other) {
    const PeView source(caller.bytes), facade(bridge.bytes), destination(target.bytes), changed(other.bytes);
    const Tables from(source), forwarding(facade), to(destination), changed_tables(changed);
    const auto copy = target;
    const PeView duplicate(copy.bytes);
    const Tables duplicates(duplicate);
    AssemblyCatalog shared, local, incomplete;
    const auto client = shared.add(source, from);
    shared.add(facade, forwarding);
    const auto provider = shared.add(destination, to);
    expect(local.add(source, from) == client, "inconsistent client slot");
    local.add(duplicate, duplicates);
    incomplete.add(source, from);
    incomplete.add(facade, forwarding);
    auto ambiguous = shared;
    ambiguous.add(duplicate, duplicates);

    uint32_t target_reference = 0;
    for (uint32_t i = 1; i <= from.count(35); ++i) {
        if (read_assembly_ref(source, from, i) == token_identity(destination, to)) target_reference = i;
    }
    expect(target_reference != 0 && target.assembly_identity == other.assembly_identity &&
           target.mvid != other.mvid, "missing Target identity control");
    BoundModules selection{shared, local, client, provider, target_reference};
    const MethodTypeResolver resolver{&selection, client * 2, provider * 2, BoundModules::resolve};

    const ByteReader bytes(caller.bytes);
    for (const auto mode : {std::string_view("shared"), std::string_view("split"), std::string_view("restored")}) {
        selection.split = mode == "split";
        uint32_t sites = 0;
        for (const auto& site : caller.methods) {
            if (site.type != "ScopeClient.Sites") continue;
            ++sites;
            const auto token = call_token(bytes, site);
            const auto path = read_linked_generic_ref(source, from, token);
            expect(read_assembly_ref(source, from, path.assembly_ref) == token_identity(facade, forwarding),
                   "expected a facade reference");
            if (mode == "shared") {
                const auto reject = [&](const AssemblyCatalog& catalog, const PeView& pe, const Tables& tables) {
                    try {
                        close_linked_method_spec(source, from, token, pe, tables, {}, {}, &catalog);
                    } catch (const ParseError& error) {
                        if (error.status == 4) return;
                        throw;
                    }
                    throw std::runtime_error("wrong closure accepted");
                };
                reject(local, destination, to);             // Missing facade.
                reject(incomplete, destination, to);        // Missing target.
                reject(shared, changed, changed_tables);    // Same assembly name, changed constraints.
                reject(ambiguous, destination, to);         // Two equal images in one closure.
            }
            const auto control = close_linked_method_spec(source, from, token, destination, to, {}, {}, &shared);
            expect(control.target_mvid == target.mvid && control.target_assembly == target.assembly_identity &&
                   control.origin.mvid == caller.mvid && control.origin.token == token, "wrong forwarded target");
            std::cout << mode << ' ' << site.name << ' ' << token << ' ';
            try {
                const auto bound = close_linked_method_spec(source, from, token, destination, to, {}, {}, resolver);
                expect(bound.declaring_type == control.declaring_type && bound.method_token == control.method_token &&
                       bound.arguments_from_source == control.arguments_from_source &&
                       bound.target_mvid == control.target_mvid, "different forwarded method");
                compare(bound.declaring_arguments, control.declaring_arguments);
                compare(bound.arguments, control.arguments);
                std::cout << bound.declaring_type << ' ' << bound.method_token << '\n';
            } catch (const ParseError& error) {
                if (!selection.split || error.status != 4) throw;
                std::cout << "rejected\n";
            }
        }
        expect(sites == 6, "incomplete forwarded sites");
    }
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc == 7 && std::string_view(argv[1]) == "--nested") {
        check_cases(read_image(argv[2]), read_image(argv[3]), argv[4], false, true, argv + 5, true);
        return 0;
    }
    if (argc == 6 && std::string_view(argv[1]) == "--scopes") {
        check_scopes(read_image(argv[2]), read_image(argv[3]), read_image(argv[4]), read_image(argv[5]));
        return 0;
    }
    expect(argc == 4 || argc == 6 || argc == 8,
           "expected Caller.dll Target.dll oracle.txt [other.dll changed.txt [System.Runtime.dll CoreLib.dll]]");
    const auto caller = read_image(argv[1]);
    const auto target = read_image(argv[2]);
    check_cases(caller, target, argv[3], false, false);
    check_cases(caller, target, argv[3], false, true, argc == 8 ? argv + 6 : nullptr);
    if (argc >= 6) {
        const auto other = read_image(argv[4]);
        expect(target.assembly_identity == other.assembly_identity && target.mvid != other.mvid,
               "missing alternate implementation");
        check_cases(caller, other, argv[5], true, false);
        check_cases(caller, other, argv[5], true, true);
    }
    return 0;
} catch (const ParseError& error) {
    std::cerr << "status=" << error.status << " offset=" << error.offset << " " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
