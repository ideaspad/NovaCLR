#include "metadata/generic_constraints.h"
#include "metadata/assembly_refs.h"
#include "metadata/image.h"
#include "metadata/linked_generic.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace {
using namespace novaclr::metadata;

void require_at(bool pass, unsigned line) {
    if (!pass) throw std::runtime_error("constraint expectation failed at line " + std::to_string(line));
}
#define check(condition) require_at((condition), __LINE__)

template<class Operation>
size_t rejects(int32_t status, Operation op) {
    try {
        op();
    } catch (const ParseError& error) {
        if (error.status == status) return error.offset;
        throw;
    }
    throw std::runtime_error("unexpectedly admitted malformed constraint");
}

TypeNode argument(const Tables& tables, int32_t code) {
    TypeNode node;
    if (code == -4 || code == -5) {
        node.kind = code == -4 ? ElementType::ValueType : ElementType::Class;
        for (uint32_t row = 1; row <= tables.count(1); ++row) {
            if (tables.string(tables.get(1, row, 1)) == (code == -4 ? "Nullable`1" : "Exception") &&
                tables.string(tables.get(1, row, 2)) == "System") node.type_token = 0x01000000u | row;
        }
        check(node.type_token != 0);
    } else if (code < 0) {
        node.kind = code == -1 ? ElementType::I4 : code == -2 ? ElementType::String : ElementType::Object;
    } else if (static_cast<uint32_t>(code) >> 24 == 1) {
        node.type_token = static_cast<uint32_t>(code);
        const auto row = node.type_token & 0xffffffu;
        check(row && row <= tables.count(1) && tables.string(tables.get(1, row, 2)) == "System");
        node.kind = ElementType::Class;
    } else {
        node.type_token = static_cast<uint32_t>(code);
        const auto base = tables.get(2, node.type_token & 0xffffffu, 3);
        const bool value = (base & 3) == 1 && tables.string(tables.get(1, base >> 2, 1)) == "ValueType";
        node.kind = value ? ElementType::ValueType : ElementType::Class;
    }
    return node;
}

void compare(const PeView& pe, const Tables& tables, std::istream& oracle, size_t expected_rows = 532) {
    uint32_t token, arity, allowed;
    int32_t first, second;
    size_t accepted = 0, denied = 0;
    while (oracle >> token >> arity >> first >> second >> allowed) {
        std::vector<TypeNode> args{argument(tables, first)};
        if (arity == 2) args.push_back(argument(tables, second));
        bool pass = true;
        try {
            validate_generic_constraints(pe, tables, token, args);
        } catch (const ParseError& error) {
            if (error.status != 5 || allowed) {
                std::cerr << "owner=" << token << " args=" << first << "," << second << '\n';
                throw;
            }
            pass = false;
        }
        if (pass != (allowed != 0)) {
            std::cerr << "accepted invalid owner=" << token << " args=" << first << "," << second << '\n';
            throw std::runtime_error("reflection mismatch");
        }
        if (pass) ++accepted;
        else ++denied;
    }
    check(oracle.eof() && accepted && denied && accepted + denied == expected_rows);
    std::cout << "reflection accepted=" << accepted << " rejected=" << denied << '\n';
}

TypeNode read_expression(std::istream& input, const Tables& tables, unsigned depth = 0) {
    int32_t code = 0;
    uint32_t count = 0, value = 0;
    check(depth < 16 && (input >> code >> count >> value) && count <= 8 && value < 2);
    if (code == -6 || code == -7) {
        check(count == 1 && value == 0);
        TypeNode array;
        array.kind = code == -6 ? ElementType::SzArray : ElementType::Array;
        if (code == -7) check((input >> array.rank) && array.rank >= 1 && array.rank <= 32);
        array.children.push_back(read_expression(input, tables, depth + 1));
        return array;
    }
    auto head = argument(tables, code);
    // A nongeneric external struct (e.g. ValueTuple) has no
    // GenericInst head. Preserve its signature kind on the TypeRef.
    if (!count) {
        if (head.type_token >> 24 == 1 && value) head.kind = ElementType::ValueType;
        return head;
    }
    head.kind = value ? ElementType::ValueType : ElementType::Class;
    TypeNode result;
    result.kind = ElementType::GenericInst;
    result.children.push_back(head);
    for (uint32_t i = 0; i < count; ++i) result.children.push_back(read_expression(input, tables, depth + 1));
    return result;
}

void compare_shapes(const PeView& pe, const Tables& tables, std::istream& oracle, size_t expected_rows) {
    uint32_t token, owners, count, expected;
    size_t accepted = 0, rejected = 0;
    while (oracle >> token >> owners >> count >> expected) {
        check(owners <= 1 && count > 0 && count <= 2);
        std::vector<TypeNode> types, args;
        for (uint32_t i = 0; i < owners; ++i) types.push_back(read_expression(oracle, tables));
        for (uint32_t i = 0; i < count; ++i) args.push_back(read_expression(oracle, tables));
        bool pass = true;
        try {
            if (owners) validate_generic_method_constraints(pe, tables, token, types, args);
            else validate_generic_constraints(pe, tables, token, args);
        } catch (const ParseError& error) {
            if (error.status != 5 || expected) {
                std::cerr << "rejected shape row=" << accepted + rejected + 1 << " owner=" << token << '\n';
                throw;
            }
            pass = false;
        }
        if (pass != (expected != 0)) {
            std::cerr << "accepted shape row=" << accepted + rejected + 1 << " owner=" << token << '\n';
            throw std::runtime_error("closed type reflection mismatch");
        }
        if (pass) ++accepted;
        else ++rejected;
    }
    check(oracle.eof() && accepted && rejected && accepted + rejected == expected_rows);
    std::cout << "closed shapes accepted=" << accepted << " rejected=" << rejected << '\n';
}

void same_expression(const TypeNode& actual, const TypeNode& expected) {
    check(actual.kind == expected.kind && actual.type_token == expected.type_token);
    check(actual.children.size() == expected.children.size());
    for (size_t i = 0; i < actual.children.size(); ++i) same_expression(actual.children[i], expected.children[i]);
}

void verify_exception_factory(const PeView& pe, const Tables& tables) {
    uint32_t token = 0;
    for (uint32_t i = 1; i <= tables.count(43); ++i) {
        const auto coded = tables.get(43, i, 0);
        if (!(coded & 1) && tables.string(tables.get(6, coded >> 1, 3)) == "GenericFactory") {
            check(!token);
            token = 0x2b000000u | i;
        }
    }
    check(token);
    const auto result = close_method_spec(pe, tables, token);
    check(result.arguments.size() == 1 && result.arguments[0].kind == ElementType::String);
    check((tables.get(6, result.method_token & 0xffffffu, 2) & 0x17) == 0x11);
    const auto base = tables.get(2, result.declaring_type & 0xffffffu, 3);
    check((base & 3) == 1 && tables.string(tables.get(1, base >> 2, 1)) == "Exception");
    const auto scope = tables.get(1, base >> 2, 0);
    check((scope & 3) == 2);
    auto reject = [&](size_t at, uint8_t byte) {
        auto bytes = pe.bytes();
        bytes.at(at) = byte;
        const PeView changed(bytes);
        const Tables view(changed);
        rejects(5, [&] { close_method_spec(changed, view, token); });
    };
    reject(tables.offset(35, scope >> 2, 0), 9);
    const auto key = tables.blob(tables.get(35, scope >> 2, 5));
    check(key.size == 8);
    reject(key.offset, static_cast<uint8_t>(pe.bytes()[key.offset] ^ 1));
    std::cout << "private exception factory=1 identity mismatches=2\n";
}

std::string slot_name(const TypeNode& type, const Tables& tables) {
    if (type.kind == ElementType::SzArray || type.kind == ElementType::Array) {
        check(type.children.size() == 1);
        const bool vector = type.kind == ElementType::SzArray;
        if (!vector) check(type.rank >= 2 && type.rank <= 32);
        return slot_name(type.children.front(), tables) + "[" + std::string(vector ? 0 : type.rank - 1, ',') + "]";
    }
    if (type.kind == ElementType::ValueType || type.kind == ElementType::Class) {
        const auto table = type.type_token >> 24;
        const auto rid = type.type_token & 0xffffffu;
        check((table == 1 || table == 2) && type.children.empty());
        return std::string(tables.string(tables.get(table, rid, 2))) + "." +
               std::string(tables.string(tables.get(table, rid, 1)));
    }
    check(type.children.empty() && !type.type_token);
    switch (type.kind) {
    case ElementType::Boolean: return "System.Boolean";
    case ElementType::Char: return "System.Char";
    case ElementType::I1: return "System.SByte";
    case ElementType::U1: return "System.Byte";
    case ElementType::I2: return "System.Int16";
    case ElementType::U2: return "System.UInt16";
    case ElementType::I4: return "System.Int32";
    case ElementType::U4: return "System.UInt32";
    case ElementType::I8: return "System.Int64";
    case ElementType::U8: return "System.UInt64";
    case ElementType::NativeInt: return "System.IntPtr";
    case ElementType::NativeUInt: return "System.UIntPtr";
    case ElementType::R4: return "System.Single";
    case ElementType::R8: return "System.Double";
    case ElementType::String: return "System.String";
    case ElementType::Object: return "System.Object";
    default: throw std::runtime_error("unrecognized closed argument");
    }
}

void compare_slots(const PeView& source, const Tables& from, const PeView& target, const Tables& to,
                   const std::string& prefix, uint32_t framework) {
    std::ifstream input(prefix + ".closed");
    AssemblyCatalog catalog;
    catalog.add(source, from);
    catalog.add(target, to);
    uint32_t count = 0;
    check(input >> count && count == 37);
    std::vector<TypeNode> arguments;
    std::set<uint32_t> sites;
    std::vector<uint32_t> scoped{framework};
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t token = 0, method = 0;
        std::string name;
        check(static_cast<bool>(input >> token >> method >> name));
        check(sites.insert(token).second);
        const auto result = close_linked_method_spec(source, from, token, target, to, {}, {}, &catalog);
        check(result.method_token == method && result.arguments.size() == 1 &&
              !result.arguments_from_source && result.declaring_arguments.empty());
        const auto& type = result.arguments.front();
        check(slot_name(type, to) == name);
        if (type.type_token >> 24 == 1) scoped.push_back(token);
        if (name == "Components.Transient") {
            TypeNode array;
            array.kind = ElementType::SzArray;
            array.children.push_back(type);
            rejects(5, [&] { validate_generic_constraints(target, to, method, {array}); });
        }
        if (type.kind == ElementType::I4) {
            check(generic_i32_parameter_count(target, to, result) == 1);
        } else {
            rejects(5, [&] { generic_i32_parameter_count(target, to, result); });
        }
        arguments.push_back(type);
    }
    size_t accepted = 0, rejected = 0;
    uint32_t token = 0, arity = 0, first = 0, second = 0;
    std::string method;
    bool expected = false;
    std::set<std::tuple<uint32_t, uint32_t, uint32_t>> rows;
    while (input >> method >> token >> arity >> first >> second >> expected) {
        check(((arity == 1 && !second) || arity == 2) && first < count && second < count);
        check(rows.emplace(token, first, second).second);
        check(to.string(to.get(6, token & 0xffffffu, 3)) == method);
        std::vector<TypeNode> types{arguments[first]};
        if (arity == 2) types.push_back(arguments[second]);
        bool pass = true;
        try {
            validate_generic_constraints(target, to, token, types);
        } catch (const ParseError& error) {
            if (error.status != 5) throw;
            pass = false;
        }
        if (pass != expected) {
            std::cerr << method << ' ' << slot_name(types.front(), to) << ' ' << slot_name(types.back(), to) << '\n';
            throw std::runtime_error("closed argument mismatch");
        }
        if (pass) ++accepted;
        else ++rejected;
    }
    check(input.eof() && accepted && rejected && accepted + rejected == count * (26 + count));
    check(framework >> 24 == 43 && scoped.size() == 4);
    for (const char* suffix : {".wrong", ".facade"}) {
        std::ifstream stream(prefix + suffix, std::ios::binary);
        const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{stream}, {});
        const PeView dependency(bytes);
        const Tables tables(dependency);
        auto occupied = catalog;
        occupied.add(dependency, tables);
        check(occupied.has_simple_name("System.Runtime"));
        for (const auto site : scoped) {
            const auto original = close_linked_method_spec(source, from, site, target, to, {}, {}, &catalog);
            rejects(4, [&] { close_linked_method_spec(source, from, site, target, to, {}, {}, &occupied); });
            const auto retry = close_linked_method_spec(source, from, site, target, to, {}, {}, &catalog);
            check(original.target_mvid == retry.target_mvid && original.method_token == retry.method_token);
        }
    }
    std::cout << "closed slots=" << count << " reflected constraints accepted=" << accepted
              << " rejected=" << rejected << " occupied scope rejections=" << scoped.size() * 2 << '\n';
}

void compare_corelib(const std::string& prefix) {
    std::ifstream binary(prefix + ".core", std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{binary}, {});
    const PeView pe(bytes);
    const Tables tables(pe);
    std::ifstream oracle(prefix + ".core.txt");
    uint32_t token, method;
    check((oracle >> token >> method) && tables.count(35) == 1);
    const auto key = tables.blob(tables.get(35, 1, 5));
    check(key.size > 8 && tables.get(35, 1, 4) == 1 && !tables.get(35, 1, 7));
    check(token_reference_identity(pe, tables, 1) ==
          "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e, Flags=0");
    const auto original = close_method_spec(pe, tables, token);
    check(original.method_token == method && original.arguments.size() == 1);
    check(slot_name(original.arguments.front(), tables) == "System.Exception");
    rejects(5, [&] { validate_generic_constraints(pe, tables, method, {argument(tables, -2)}); });
    const auto name = tables.get(35, 1, 6);
    const auto culture = tables.offset(35, 1, 7);
    check(name <= 0xffffu);
    for (size_t offset : {pe.stream("#Strings").offset + name, tables.offset(35, 1, 0),
                          culture, tables.offset(35, 1, 4) + 1, key.offset + key.size - 1}) {
        auto changed = bytes;
        if (offset == culture) {
            changed.at(culture) = static_cast<uint8_t>(name);
            changed.at(culture + 1) = static_cast<uint8_t>(name >> 8);
        } else {
            changed.at(offset) ^= 1;
        }
        const PeView other(changed);
        const Tables view(other);
        rejects(5, [&] { close_method_spec(other, view, token); });
        check(close_method_spec(pe, tables, token).method_token == method);
    }
    std::cout << "direct CoreLib accepted=1 rejected=1 identity mismatches=5 recovered=5\n";
}

size_t add_dependency(AssemblyCatalog& complete, const std::string& path, AssemblyCatalog* indexed = nullptr) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(stream.tellg());
    check(size > 0 && static_cast<uint64_t>(size) <= AssemblyCatalog::max_snapshot_bytes);
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    stream.seekg(0);
    check(static_cast<bool>(stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size))));
    const PeView pe(bytes);
    const Tables tables(pe);
    if (indexed) indexed->add(pe, tables);
    // The catalog must retain its own view after all three locals expire.
    return complete.add_view(pe, tables);
}

void compare_substitutions(const PeView& source, const Tables& from, const PeView& target, const Tables& to,
                           const std::string& prefix, bool declarations, const AssemblyCatalog& missing,
                           const AssemblyCatalog& facade, const AssemblyCatalog& indexed,
                           const AssemblyCatalog& complete, size_t core_index) {
    std::ifstream oracle(prefix + (declarations ? ".declarations" : ".lists"));
    uint32_t open, token, method, forwarded;
    check(static_cast<bool>(oracle >> open));
    size_t accepted = 0, rejected = 0;
    std::map<std::string, uint32_t> calls;
    std::set<uint32_t> sites;
    std::string site;
    while (oracle >> site >> token >> method >> forwarded) {
        try {
            check(sites.insert(token).second && calls.emplace(site, token).second);
            const auto bind = [&](const AssemblyCatalog& catalog) {
                return close_linked_method_spec(source, from, token, target, to, {}, {}, &catalog);
            };
            if (declarations && site == "Handlers") {
                check(bind(missing).method_token == method);
            } else {
                check(rejects(declarations ? 5 : 4, [&] { bind(missing); }) != 0);
            }
            check(rejects(4, [&] { bind(facade); }) != 0);
            check(rejects(4, [&] { bind(indexed); }) != 0);
            const auto value = bind(complete);
            check(value.method_token == method && value.arguments_from_source && value.arguments.size() == 1);
            check(value.arguments.front().kind == ElementType::GenericInst);
            rejects(5, [&] { generic_i32_parameter_count(target, to, value); });
            if (declarations) {
                const auto result = close_method_hierarchy(source, from, token, target, to, {}, {}, complete);
                check(result.method_token == method && result.hierarchy_has_non_scalar);
            }
            const auto substitute = [&] {
                return close_linked_method_spec(source, from, open, target, to, {}, value.arguments, &complete);
            };
            if (forwarded) {
                const auto result = substitute();
                check(result.method_token == forwarded && result.arguments_from_source);
                ++accepted;
            } else {
                rejects(5, substitute);
                ++rejected;
            }
        } catch (...) {
            std::cerr << "framework substitution site=" << site << " token=" << token << '\n';
            throw;
        }
    }
    if (!declarations) {
        check(oracle.eof() && sites.size() == 7 && accepted == 3 && rejected == 4);
        std::cout << "framework collections=" << sites.size() << " substituted=" << accepted
                  << " rejected=" << rejected << " unbound=" << sites.size() * 3 << '\n';
        return;
    }
    check(oracle.eof() && sites.size() == 5 && accepted == 1 && rejected == 4);
    // A symbolic lookup would accept Handlers even after removing the
    // contravariance. A closed interface must also honor its real bounds.
    const auto& core = complete.open(core_index);
    const auto& rows = core.tables;
    uint32_t parameter = 0;
    for (uint32_t row = 1; row <= rows.count(42); ++row) {
        const auto owner = rows.get(42, row, 2);
        if ((owner & 1) || rows.string(rows.get(2, owner >> 1, 1)) != "IObserver`1" ||
            rows.string(rows.get(2, owner >> 1, 2)) != "System") continue;
        check(!parameter);
        parameter = row;
    }
    check(parameter && (rows.get(42, parameter, 1) & 3) == 2);
    for (bool special : {false, true}) {
        auto bytes = core.pe.bytes();
        auto& flags = bytes.at(rows.offset(42, parameter, 1));
        flags = static_cast<uint8_t>(special ? flags | 8 : flags & ~3u);
        const PeView changed(bytes);
        const Tables view(changed);
        auto altered = facade;
        altered.add_view(changed, view);
        const auto call = calls.at(special ? "Channel" : "Handlers");
        const auto bind = [&](const AssemblyCatalog& graph) {
            return close_linked_method_spec(source, from, call, target, to, {}, {}, &graph);
        };
        check(rejects(special ? 5 : 3, [&] { bind(altered); }) != 0);
        check(bind(complete).origin.token == call);
    }
    std::cout << "framework declarations=" << sites.size() << " substituted=" << accepted
              << " rejected=" << rejected << " missing views=10 symbolic=1 unsupported=4"
              << " altered declarations=2 recovered=2\n";
}

void compare_collections(const PeView& source, const Tables& from, const PeView& target, const Tables& to,
                         const std::string& prefix) {
    AssemblyCatalog missing;
    missing.add(source, from);
    missing.add(target, to);
    add_dependency(missing, prefix + ".contracts");
    auto facade = missing;
    add_dependency(facade, prefix + ".facade");
    add_dependency(facade, prefix + ".collections");
    auto complete = facade, indexed = facade;
    const auto core = add_dependency(complete, prefix + ".corelib", &indexed);
    for (bool declarations : {false, true}) {
        compare_substitutions(source, from, target, to, prefix, declarations, missing, facade, indexed, complete, core);
    }
}

void compare_contracts(const PeView& source, const Tables& from, const PeView& target, const Tables& to,
                       const std::string& prefix) {
    AssemblyCatalog missing;
    missing.add(source, from);
    missing.add(target, to);
    auto indexed = missing, complete = missing;
    const auto index = add_dependency(complete, prefix + ".contracts", &indexed);
    const auto& contracts = complete.open(index);
    auto duplicate = complete;
    duplicate.add(contracts.pe, contracts.tables);
    std::ifstream oracle(prefix + ".third");
    std::string site;
    uint32_t token, arg, method;
    bool caller_scope;
    size_t accepted = 0, rejected = 0, scoped = 0;
    while (oracle >> site >> token >> arg >> method >> caller_scope) {
        std::vector<TypeNode> args;
        if (arg) {
            TypeNode local;
            local.kind = ElementType::Class;
            local.type_token = arg;
            args.push_back(local);
        }
        const auto bind = [&](const AssemblyCatalog* catalog) {
            return close_linked_method_spec(source, from, token, target, to, {}, args, catalog);
        };
        try {
            check(rejects(4, [&] { bind(nullptr); }) != 0);
            check(rejects(4, [&] { bind(&missing); }) != 0);
            check(rejects(4, [&] { bind(&indexed); }) != 0);
            check(rejects(4, [&] { bind(&duplicate); }) != 0);
            if (!method) {
                rejects(5, [&] { bind(&complete); });
                ++rejected;
                continue;
            }
            const auto closed = bind(&complete);
            check(closed.origin.token == token && closed.method_token == method);
            check(closed.arguments_from_source == caller_scope && closed.declaring_origins.empty());
            rejects(5, [&] { generic_i32_parameter_count(target, to, closed); });
            if (caller_scope) ++scoped;
            ++accepted;
        } catch (...) {
            std::cerr << "third assembly site=" << site << " token=" << token << '\n';
            throw;
        }
    }
    check(oracle.eof() && accepted == 9 && rejected == 1 && scoped == 8);
    std::cout << "third assembly accepted=" << accepted << " rejected=" << rejected
              << " caller scope=" << scoped << " unbound or ambiguous=" << 4 * (accepted + rejected) << '\n';
}

// Serialize the closed trees independently of the constraint checker. Resolve
// remaining TypeRefs to the same module and definition tokens as reflection.
struct ProjectedShape {
    const PeView& source;
    const Tables& from;
    const PeView& target;
    const Tables& to;
    const AssemblyCatalog& catalog;
    const ClosedMethodSpec& call;
    size_t nodes = 0;
    size_t names = 0;

    std::string describe(const TypeNode& type, bool declaring) {
        const auto index = nodes++;
        if (type.kind == ElementType::GenericInst) {
            check(type.children.size() >= 2);
            auto name = describe(type.children.front(), declaring) + "<";
            for (size_t i = 1; i < type.children.size(); ++i) {
                if (i > 1) name += ',';
                name += describe(type.children[i], declaring);
            }
            return name + ">";
        }
        if (type.kind == ElementType::SzArray || type.kind == ElementType::Array) {
            check(type.children.size() == 1 && type.rank <= 32);
            check((type.kind == ElementType::SzArray) == (type.rank == 0));
            auto name = describe(type.children.front(), declaring);
            return name + "[" + std::string(type.rank ? type.rank - 1 : 0, ',') + "]";
        }
        check(type.children.empty());
        if (type.kind == ElementType::I4) return "i4";
        if (type.kind == ElementType::U4) return "u4";
        if (type.kind == ElementType::I8) return "i8";
        check(type.kind == ElementType::Class || type.kind == ElementType::ValueType);
        const auto caller = catalog.find(source, from).value();
        const auto start = catalog.find(target, to).value();
        auto module = call.arguments_from_source ? caller : start;
        auto token = type.type_token;
        if (declaring && !call.declaring_origins.empty()) {
            const auto& item = call.declaring_origins.at(names++);
            check(item.node_index == index && item.type_token == token);
            if (item.module == ArgumentModule::Hierarchy) {
                check(item.step + 1 < call.hierarchy.size());
                module = call.hierarchy.at(item.step).module;
            } else {
                check(item.module == ArgumentModule::Source || item.module == ArgumentModule::Target);
                module = item.module == ArgumentModule::Source ? caller : start;
            }
        }
        if (token >> 24 == 1) {
            const auto& tables = module == caller ? from : module == start ? to : catalog.open(module).tables;
            const auto ref = read_reference_path(tables, token);
            const auto resolved = catalog.resolve(module, ref.assembly_ref, ref.type);
            module = resolved.module;
            token = 0x02000000u | resolved.type_rid;
        }
        check(token >> 24 == 2);
        if (module == caller) return "S" + std::to_string(token);
        if (module == start) return "T" + std::to_string(token);
        check(call.hierarchy.size() == 3 && call.hierarchy[1].module == module);
        return "M" + std::to_string(token);
    }

    std::string describe(const std::vector<TypeNode>& types, bool declaring) {
        if (types.empty()) return "-";
        std::string result;
        for (const auto& type : types) {
            if (!result.empty()) result += '|';
            result += describe(type, declaring);
        }
        return result;
    }
};

void check_bad_origins(const ProjectedShape& shape) {
    const auto& call = shape.call;
    check(call.declaring_origins.size() == 2);
    check(call.declaring_origins[0].type_token == call.declaring_origins[1].type_token);
    check(call.declaring_origins[0].module != call.declaring_origins[1].module);
    generic_detail::PendingCall pending{};
    pending.head.kind = ElementType::Class;
    pending.head.type_token = call.declaring_type;
    const generic_detail::LinkedModules linked{shape.source, shape.from,
        [](const PeView&, const Tables&, uint32_t, size_t at) -> generic_detail::GenericDefinition {
            throw ParseError{4, at, "unexpected third module"};
        }, {}};
    const auto validate = [&] {
        generic_detail::validate_target(shape.target, shape.to, pending, &linked);
    };
    pending.call = call;
    validate();
    const auto malformed = [&](auto mutate) {
        pending.call = call;
        mutate(pending.call.declaring_origins);
        rejects(3, validate);
    };
    malformed([](auto& entries) { entries.pop_back(); });
    malformed([](auto& entries) { entries.push_back(entries.front()); });
    malformed([](auto& entries) { ++entries[0].node_index; });
    malformed([](auto& entries) { ++entries[1].type_token; });
    malformed([](auto& entries) { entries[0].module = static_cast<ArgumentModule>(9); });
    malformed([](auto& entries) { entries[0].module = entries[1].module; });
    pending.call = call;
    pending.call.arguments_from_source = false;
    rejects(3, validate);
    pending.call = call;
    validate();
}

void compare_lift(const PeView& source, const Tables& from, const PeView& target, const Tables& to,
                  const AssemblyCatalog& catalog, const std::string& prefix) {
    std::ifstream oracle(prefix + ".lift");
    uint32_t token, method, owner;
    check(static_cast<bool>(oracle >> token >> method >> owner));
    for (bool hierarchy : {false, true}) {
        auto value = hierarchy ? close_method_hierarchy(source, from, token, target, to, {}, {}, catalog) :
                                 close_linked_method_spec(source, from, token, target, to, {}, {}, &catalog);
        check(value.method_token == method && value.declaring_type == owner && value.arguments_from_source);
        check(value.declaring_arguments.size() == 2 && value.declaring_origins.size() == 5);
        const auto& signature = value.declaring_arguments.front().children.at(0);
        check(signature.kind == ElementType::FunctionPointer && signature.calling_convention == 9);
        check(signature.children.size() == 3 && signature.required_parameter_count == 2);
        const auto& first = signature.children[0];
        const auto& second = first.children.at(0);
        check(first.kind == ElementType::OptionalModifier && second.kind == ElementType::OptionalModifier);
        check(second.children.at(0).kind == ElementType::I4);
        check(signature.children[1].type_token == signature.children[2].type_token);
        const auto& entries = value.declaring_origins;
        for (size_t i = 0; i < entries.size(); ++i) {
            const auto expected = hierarchy ? ArgumentModule::Hierarchy : ArgumentModule::Target;
            check(entries[i].module == (i < 3 ? expected : ArgumentModule::Source) && entries[i].step == 0);
            check(entries[i].node_index == i + (i < 2 ? 2u : 3u));
        }
        check(entries[0].type_token == first.type_token && entries[1].type_token == second.type_token);
        check(entries[2].type_token == signature.children[1].type_token);
        check(entries[3].type_token == entries[2].type_token && entries[4].type_token == entries[2].type_token);
        check(!hierarchy || value.hierarchy_has_non_scalar);
        rejects(5, [&] { generic_i32_parameter_count(target, to, value); });
    }
}

void compare_mixed(const PeView& source, const Tables& from, const std::string& prefix) {
    std::ifstream binary(prefix + ".rebased", std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{binary}, {});
    const PeView target(bytes);
    const Tables to(target);
    AssemblyCatalog catalog;
    catalog.add(source, from);
    catalog.add(target, to);
    compare_lift(source, from, target, to, catalog, prefix);
    std::ifstream oracle(prefix + ".mixed");
    std::string site, types, methods;
    uint32_t token, method, owner = 0;
    size_t accepted = 0, rejected = 0, mixed = 0, checked_origins = 0;
    while (oracle >> site >> token >> method) {
        try {
            if (method) check(static_cast<bool>(oracle >> owner >> types >> methods));
            for (bool registered : {false, true}) {
                const auto bind = [&] {
                    return close_linked_method_spec(source, from, token, target, to, {}, {},
                                                    registered ? &catalog : nullptr);
                };
                if (!method) {
                    check(site == "DroppedBad" || site == "LeftBad" || site == "RightBad");
                    check(rejects(5, bind) != 0);
                    ++rejected;
                    continue;
                }
                const auto call = bind();
                check(call.origin.token == token && call.method_token == method && call.declaring_type == owner);
                check(call.referenced_type >> 24 == 2 && call.referenced_type != owner);
                ProjectedShape shape{source, from, target, to, catalog, call};
                check(shape.describe(call.declaring_arguments, true) == types);
                check(shape.names == call.declaring_origins.size());
                check(shape.describe(call.arguments, false) == methods);
                const bool single = site == "Dropped" || site == "TargetOnly" || site == "SourceOnly";
                check(call.declaring_origins.empty() == single);
                check(call.arguments_from_source == (!single || site == "SourceOnly"));
                if (!single) {
                    ++mixed;
                    check(shape.names == (site == "Nested" ? 5u : site == "MethodOnly" ? 1u : 2u));
                }
                if (site == "Raw" && registered) {
                    check_bad_origins(shape);
                    ++checked_origins;
                }
                rejects(5, [&] { generic_i32_parameter_count(target, to, call); });
                ++accepted;
            }
        } catch (...) {
            std::cerr << "projected site=" << site << " token=" << token << '\n';
            throw;
        }
    }
    check(oracle.eof() && accepted == 18 && rejected == 6 && mixed == 12 && checked_origins == 1);
    std::cout << "projected direct/catalog accepted=" << accepted << " rejected=" << rejected
              << " mixed=" << mixed << " malformed origins=7 recovered=1\n";
}

struct PathReaders {
    const AssemblyCatalog& catalog;
    std::map<size_t, MethodSignatureReader> readers{};

    static const MethodSignatureReader& read(void* user, size_t module) {
        auto& self = *static_cast<PathReaders*>(user);
        const auto& view = self.catalog.open(module);
        return self.readers.try_emplace(module, view.pe, view.tables).first->second;
    }

    static std::optional<ResolvedType> resolve(void* user, size_t module, uint32_t ref, std::string_view name) {
        const auto& self = *static_cast<const PathReaders*>(user);
        const auto& item = self.catalog.open(module);
        if (!ref) return self.catalog.resolve(read_assembly_identity(item.pe, item.tables), name);
        if (generic_detail::standard_library(token_reference_identity(item.pe, item.tables, ref))) {
            return std::nullopt;
        }
        return self.catalog.resolve(module, ref, name);
    }
};

void compare_hierarchy(const PeView& source, const Tables& from, const std::string& prefix, bool strict) {
    AssemblyCatalog missing;
    const auto caller = missing.add_view(source, from);
    const auto start = add_dependency(missing, prefix + ".rebased");
    const auto& target = missing.open(start);
    const auto inputs = strict ? prefix + ".strict" : prefix;
    auto indexed = missing;
    const auto middle = add_dependency(missing, inputs + ".middle", &indexed);
    auto complete = missing;
    const auto root = add_dependency(complete, prefix + ".root");
    auto duplicate = complete;
    duplicate.add(complete.open(middle).pe, complete.open(middle).tables);
    PathReaders readers{complete};
    const MethodHierarchyResolver resolver{&readers, caller, start, PathReaders::read, PathReaders::resolve};
    std::ifstream oracle(inputs + ".paths");
    std::string site, types, methods;
    uint32_t token, method, owner = 0;
    size_t accepted = 0, rejected = 0, scalar = 0, unbound = 0;
    while (oracle >> site >> token >> method) {
        try {
            if (method) check(static_cast<bool>(oracle >> owner >> types >> methods));
            std::vector<TypeNode> type_args, method_args;
            if (site == "Combined") {
                type_args.emplace_back().kind = ElementType::I4;
                method_args.emplace_back().kind = ElementType::U4;
            }
            const auto bind = [&](const AssemblyCatalog& catalog) {
                return close_method_hierarchy(source, from, token, target.pe, target.tables,
                                              type_args, method_args, catalog);
            };
            // The old entry must not silently walk into another definition.
            rejects(4, [&] {
                close_linked_method_spec(source, from, token, target.pe, target.tables,
                                         type_args, method_args, &complete);
            });
            for (const auto* catalog : {&missing, &indexed, &duplicate}) {
                check(rejects(4, [&] { bind(*catalog); }) != 0);
                ++unbound;
            }
            for (bool by_slot : {false, true}) {
                const auto close = [&] {
                    return by_slot ? close_method_hierarchy(token, type_args, method_args, resolver) : bind(complete);
                };
                if (!method) {
                    check(rejects(5, close) != 0);
                    ++rejected;
                    continue;
                }
                const auto call = close();
                check(call.method_token == method && call.origin.token == token && call.declaring_type == owner);
                check(call.referenced_module == start && call.declaring_module == root && call.hierarchy.size() == 3);
                check(call.hierarchy.front().module == start && call.hierarchy[1].module == middle &&
                      call.hierarchy.back().module == root);
                check(call.referenced_type == (0x02000000u | call.hierarchy.front().type_rid));
                check(call.declaring_type == (0x02000000u | call.hierarchy.back().type_rid));
                const auto& end = complete.open(root);
                check(call.target_assembly == read_assembly_identity(end.pe, end.tables));
                ProjectedShape shape{source, from, target.pe, target.tables, complete, call};
                check(shape.describe(call.declaring_arguments, true) == types);
                check(shape.names == call.declaring_origins.size());
                check(shape.describe(call.arguments, false) == methods);
                const bool named = site == "Distinct" || site == "Composed" || site == "Constraint";
                check(call.declaring_origins.empty() == !named);
                check(call.hierarchy_has_non_scalar == (named || site == "ErasedName" ||
                      site == "ReferenceFlag" || site == "ReferenceBound"));
                if (call.hierarchy_has_non_scalar) {
                    rejects(5, [&] { generic_i32_parameter_count(end.pe, end.tables, call); });
                } else {
                    if (site == "Erased") check(generic_i32_parameter_count(end.pe, end.tables, call) == 0);
                    ++scalar;
                }
                ++accepted;
            }
        } catch (...) {
            std::cerr << "hierarchy site=" << site << " strict=" << strict << " token=" << token << '\n';
            throw;
        }
    }
    check(oracle.eof() && accepted == (strict ? 12u : 26u) && rejected == (strict ? 20u : 6u));
    check(scalar == (strict ? 2u : 14u) && unbound == 48);
    std::cout << "hierarchy " << (strict ? "strict" : "regular") << " accepted=" << accepted
              << " rejected=" << rejected << " scalar=" << scalar << " unbound=" << unbound << '\n';
}

struct SignatureScope {
    const PeView& pe;
    const Tables& tables;
};

void same_tree(const TypeNode& actual, const TypeNode& original, const SignatureScope* source = nullptr,
               const SignatureScope* target = nullptr) {
    check(actual.kind == original.kind && actual.file_offset == original.file_offset);
    if (source && target && original.type_token) {
        const auto before = read_reference_path(source->tables, original.type_token);
        const auto after = read_reference_path(target->tables, actual.type_token);
        check(before.type == after.type);
        check(token_reference_identity(source->pe, source->tables, before.assembly_ref) ==
              token_reference_identity(target->pe, target->tables, after.assembly_ref));
    } else check(actual.type_token == original.type_token);
    check(actual.variable == original.variable);
    check(actual.rank == original.rank && actual.sizes == original.sizes && actual.lower_bounds == original.lower_bounds);
    check(actual.calling_convention == original.calling_convention);
    check(actual.required_parameter_count == original.required_parameter_count);
    check(actual.children.size() == original.children.size());
    for (size_t i = 0; i < actual.children.size(); ++i) {
        same_tree(actual.children[i], original.children[i], source, target);
    }
}

void array_negatives(const PeView& pe, const Tables& tables, uint32_t assign, const TypeNode& pointer,
                     const TypeNode& function) {
    const auto validate = [&](const TypeNode& type) {
        validate_generic_constraints(pe, tables, assign, {type, argument(tables, -3)});
    };
    for (const auto* node : {&pointer, &function}) {
        rejects(5, [&] { validate(node->children.at(0)); });
        validate(*node);
    }
    const uint8_t direct[] = {0x0a, 1, 0x0f, 8};
    const uint8_t callable[] = {0x0a, 1, 0x1b, 0, 0, 1};
    check(rejects(3, [&] { decode_method_spec(direct, sizeof(direct), 100, {}); }) == 102);
    check(rejects(3, [&] { decode_method_spec(callable, sizeof(callable), 100, {}); }) == 102);
    auto bad = function;
    auto& signature = bad.children.at(0);
    signature.calling_convention = 0xff;
    rejects(3, [&] { validate(bad); });
    signature.calling_convention = 9;
    signature.children.at(1).kind = ElementType::Void;
    rejects(3, [&] { validate(bad); });
    signature.children.at(1).kind = ElementType::I4;
    auto& mod = signature.children.at(0);
    check(mod.kind == ElementType::OptionalModifier);
    const auto rid = mod.type_token & 0xffffffu;
    check(mod.type_token >> 24 == 1);
    const auto ref = tables.get(1, rid, 0);
    check((ref & 3) == 2);
    auto changed = pe.bytes();
    changed.at(tables.offset(35, ref >> 2, 0)) ^= 1;
    const PeView changed_pe(changed);
    const Tables changed_tables(changed_pe);
    check(rejects(5, [&] {
        validate_generic_constraints(changed_pe, changed_tables, assign, {function, argument(changed_tables, -3)});
    }) != 0);
    mod.type_token = 0x01ffffffu;
    check(rejects(3, [&] { validate(bad); }) == mod.file_offset);
    mod.type_token = 0;
    rejects(3, [&] { validate(bad); });
    auto deep = pointer;
    const auto& leaf = pointer.children.at(0).children.at(0);
    check(leaf.kind == ElementType::I4 && leaf.file_offset);
    for (size_t depth = 3; depth <= 64; ++depth) {
        if (depth == 64) validate(deep);
        TypeNode next;
        next.kind = ElementType::Pointer;
        next.file_offset = pointer.children.front().file_offset;
        next.children.push_back(std::move(deep.children.front()));
        deep.children.front() = std::move(next);
    }
    check(rejects(7, [&] { validate(deep); }) == leaf.file_offset);
    validate(function);
}

void compare_signature_arrays(const PeView& source, const Tables& from, const PeView& target, const Tables& to,
                              const AssemblyCatalog& catalog, const std::string& prefix) {
    std::ifstream input(prefix + ".arrays");
    uint32_t count, assign, token, method;
    check((input >> count >> assign) && count == 31);
    std::vector<TypeNode> types;
    std::map<std::string, size_t> sites;
    for (size_t i = 0; i < count; ++i) {
        std::string name;
        check((input >> name >> token >> method) && sites.emplace(name, i).second);
        const auto raw = read_method_spec(source, from, token);
        check(raw.arguments.size() == 1);
        types.push_back(raw.arguments.front());
        try {
            const auto direct = close_linked_method_spec(source, from, token, target, to, {}, {}, &catalog);
            const auto path = close_method_hierarchy(source, from, token, target, to, {}, {}, catalog);
            check(path.hierarchy_has_non_scalar);
            for (const auto* closed : {&direct, &path}) {
                check(closed->origin.token == token && closed->method_token == method && closed->arguments.size() == 1);
                const SignatureScope caller{source, from}, callee{target, to};
                same_tree(closed->arguments.front(), types.back(), &caller,
                          closed->arguments_from_source ? nullptr : &callee);
                rejects(5, [&] { generic_i32_parameter_count(target, to, *closed); });
            }
        } catch (...) {
            std::cerr << "array signature " << name << " token=" << token << '\n';
            throw;
        }
    }
    size_t accepted = 0;
    for (size_t a = 0; a < types.size(); ++a) {
        for (size_t b = 0; b < types.size(); ++b) {
            uint32_t expected;
            check((input >> expected) && expected <= 1);
            bool passed = true;
            try {
                validate_generic_constraints(source, from, assign, {types[a], types[b]});
            } catch (const ParseError& error) {
                if (error.status != 5) throw;
                passed = false;
            }
            if (passed != (expected == 1)) {
                std::cerr << "array assignment " << a << " -> " << b << " expected=" << expected << '\n';
                throw std::runtime_error("array constraint mismatch");
            }
            if (passed) ++accepted;
        }
    }
    array_negatives(source, from, assign, types.at(sites.at("Pointer")), types.at(sites.at("Modified")));
    check(static_cast<bool>(input >> token >> method));
    const auto local = close_method_spec(source, from, token);
    check(local.method_token == method && local.arguments.size() == 1 && local.declaring_arguments.size() == 1);
    check(local.declaring_arguments.front().children.at(0).kind == ElementType::Pointer);
    same_tree(local.arguments.front(), read_method_spec(source, from, token).arguments.at(0));
    uint32_t shared = 0;
    for (uint32_t i = 0; i < 2; ++i) {
        uint32_t swapped;
        check((input >> token >> method >> swapped) && i == swapped && (!shared || token == shared));
        shared = token;
        auto a = argument(from, -1), b = a;
        b.kind = ElementType::U4;
        if (i) std::swap(a, b);
        const auto projection = close_method_hierarchy(source, from, token, target, to, {a}, {b}, catalog);
        check(projection.method_token == method && projection.hierarchy_has_non_scalar);
        const auto& function = projection.arguments.at(0).children.at(0);
        check(function.kind == ElementType::FunctionPointer && function.children.size() == 3);
        check(function.children[0].kind == ElementType::SzArray);
        check(function.children[0].children.at(0).kind == a.kind);
        check(function.children[1].kind == a.kind && function.children[2].kind == b.kind);
    }
    check((input >> std::ws).eof());
    std::cout << "pointer array sites=" << count << " assigned=" << accepted
              << " rejected=" << count * count - accepted << " local=1 swapped=2 negative cases=10\n";
}

void compare_linked(const PeView& source, const Tables& from, const PeView& target, const Tables& to,
                    const std::string& prefix) {
    std::ifstream oracle(prefix);
    size_t accepted = 0, rejected = 0, local = 0;
    const auto image = parse_image(target.bytes().data(), target.bytes().size());
    const auto source_image = parse_image(source.bytes().data(), source.bytes().size());
    AssemblyCatalog catalog;
    catalog.add(source, from);
    catalog.add(target, to);
    size_t projected = 0;
    std::string site;
    uint32_t token, value = 0, number = 0, named = 0, other = 0, own = 0, pair = 0;
    uint32_t framework = 0;
    bool same_module = false, expected = false;
    while (oracle >> site >> token >> same_module) {
        const std::vector<TypeNode> types{read_expression(oracle, from)};
        const std::vector<TypeNode> methods{read_expression(oracle, from)};
        check(static_cast<bool>(oracle >> expected));
        if (site == "Value") value = token;
        if (site == "Number") number = token;
        if (site == "Named") named = token;
        if (site == "Other") other = token;
        if (site == "Two") pair = token;
        if (site == "Framework") framework = token;
        if (same_module) own = token;
        try {
            if (!same_module && !expected) {
                rejects(5, [&] {
                    close_linked_method_spec(source, from, token, target, to, types, methods, &catalog);
                });
            }
            const auto result = same_module ? close_method_spec(source, from, token, types, methods) :
                close_linked_method_spec(source, from, token, target, to, types, methods);
            uint32_t method = 0, owner = 0, type_count = 0, arg_count = 0;
            std::string name;
            check(expected && (oracle >> method >> owner >> name >> type_count >> arg_count));
            check(result.origin.token == token && result.method_token == method && result.declaring_type == owner &&
                  result.referenced_type == owner && result.declaring_origins.empty());
            const auto guid = from.guid(from.get(0, 1, 2));
            check(std::equal(result.origin.mvid.begin(), result.origin.mvid.end(),
                             source.bytes().begin() + static_cast<std::ptrdiff_t>(guid.offset)));
            if (same_module) {
                ++local;
            } else {
                const auto linked = close_linked_method_spec(source, from, token, target, to,
                                                              types, methods, &catalog);
                check(linked.method_token == method && linked.declaring_type == owner &&
                      linked.origin.mvid == source_image.mvid && linked.target_mvid == image.mvid);
                const auto ref = read_linked_generic_ref(source, from, token);
                check(read_assembly_ref(source, from, ref.assembly_ref) ==
                      "Remote, Version=3.4.5.6, Culture=neutral, PublicKeyToken=null, Flags=0");
                check(read_assembly_identity(target, to) ==
                      "Remote, Version=3.4.5.6, Culture=neutral, PublicKey=null, Flags=0");
                check(ref.type == name);
                const bool i32 = site == "Value" || site == "Compare" || site == "Direct" ||
                                 site == "Binary" || site == "Zero" || site == "Two" || site == "Eight" ||
                                 site == "ValueArg" || ((site == "MethodArg" || site == "Both") &&
                                                       methods[0].kind == ElementType::I4);
                const Method* selected = nullptr;
                uint32_t arity = UINT32_MAX;
                const auto status = validate_linked_i32(image, result, selected, arity);
                if (i32) {
                    const bool binary = site == "Binary" || site == "Two" || site == "Both";
                    const uint32_t expected_arity = binary ? 2 : (site == "Zero" ? 0 : 1);
                    check(status == 0 && arity == expected_arity && selected == &image.methods[(method & 0xffffffu) - 1]);
                    check(!selected->supported && selected->il_size);
                    if (site == "Two" || site == "Both" || site == "Eight") {
                        check(!selected->locals_i32 && selected->local_count == (binary ? 3u : 1u));
                    }
                    ++projected;
                } else {
                    check(status == 5 && !selected && arity == UINT32_MAX);
                }
                ++accepted;
            }
            const auto& module = same_module ? from : to;
            check(result.declaring_arguments.size() == type_count && result.arguments.size() == arg_count);
            for (const auto& arg : result.declaring_arguments) same_expression(arg, read_expression(oracle, module));
            for (const auto& arg : result.arguments) same_expression(arg, read_expression(oracle, module));
        } catch (const ParseError& error) {
            if (expected || error.status != 5) {
                std::cerr << "linked site=" << site << " token=" << token << '\n';
                throw;
            }
            ++rejected;
        } catch (const std::runtime_error&) {
            std::cerr << "linked site=" << site << " token=" << token << '\n';
            throw;
        }
    }
    check(oracle.eof() && accepted + rejected == 60 && local == 1 && projected == 14);
    check(value && number && named && other && own && pair);
    const auto resolved = close_linked_method_spec(source, from, value, target, to);
    const Method* unchanged = &image.methods[0];
    uint32_t previous = 19;
    check(validate_linked_i32(source_image, resolved, unchanged, previous) == 4);
    auto stale = resolved;
    stale.target_mvid[0] ^= 1;
    check(validate_linked_i32(image, stale, unchanged, previous) == 4);
    const auto multi = close_linked_method_spec(source, from, pair, target, to);
    auto damaged = image;
    auto& selected = damaged.methods.at((multi.method_token & 0xffffffu) - 1);
    const auto locals = to.blob(to.get(17, selected.local_signature & 0xffffffu, 0));
    check(locals.size == 7 && image.bytes.at(locals.offset + 2) == 0x1e &&
          image.bytes.at(locals.offset + 4) == 0x1e && image.bytes.at(locals.offset + 6) == 9);
    ++selected.local_count;
    check(validate_linked_i32(damaged, multi, unchanged, previous) == 3);
    --selected.local_count;
    damaged.bytes.at(locals.offset + 5) = 2;
    check(validate_linked_i32(damaged, multi, unchanged, previous) == 3);
    damaged.bytes.at(locals.offset + 5) = 8;
    damaged.bytes.at(locals.offset + 4) = 0x45; // pinned I4
    check(validate_linked_i32(damaged, multi, unchanged, previous) == 5);
    damaged.bytes.at(locals.offset + 4) = 0x10; // byref I4
    check(validate_linked_i32(damaged, multi, unchanged, previous) == 5);
    damaged.bytes.at(locals.offset + 4) = 0x1e;
    damaged.bytes.at(locals.offset + 5) = 1;
    damaged.bytes.at(locals.offset + 6) = 0x0a; // I8
    check(validate_linked_i32(damaged, multi, unchanged, previous) == 5);
    check(unchanged == &image.methods[0] && previous == 19);
    const auto method = resolved.method_token & 0xffffff;
    const auto owner = resolved.declaring_type & 0xffffff;
    const auto edit_target = [&](size_t at, uint8_t byte, int32_t status) {
        auto bytes = target.bytes();
        bytes.at(at) = byte;
        const PeView changed(bytes);
        const Tables view(changed);
        rejects(status, [&] { close_linked_method_spec(source, from, value, changed, view); });
    };
    edit_target(to.offset(32, 1, 1), 2, 4); // actual assembly version differs
    edit_target(to.offset(6, method, 2), 0x11, 5); // private static
    edit_target(to.offset(2, owner, 0), 0, 5); // top-level type no longer public
    uint32_t param = 0;
    for (uint32_t row = 1; row <= to.count(42); ++row) {
        if (to.get(42, row, 2) == ((method << 1) | 1)) param = row;
    }
    check(param != 0);
    edit_target(to.offset(42, param, 1), 4, 5);
    const auto edit_source = [&](uint32_t spec, size_t at, uint8_t byte, int32_t status) {
        auto bytes = source.bytes();
        bytes.at(at) = byte;
        const PeView changed(bytes);
        const Tables view(changed);
        rejects(status, [&] { close_linked_method_spec(changed, view, spec, target, to); });
    };
    const auto ref = read_linked_generic_ref(source, from, value);
    edit_source(value, from.offset(35, ref.assembly_ref, 0), 2, 4);
    const auto number_ref = read_method_spec(source, from, number).method_token;
    const auto signature = from.blob(from.get(10, number_ref & 0xffffff, 2));
    check(source.bytes()[signature.offset + signature.size - 1] == 8);
    edit_source(number, signature.offset + signature.size - 1, 9, 4); // UInt32 cannot match Int32
    const auto named_method = close_linked_method_spec(source, from, named, target, to).method_token & 0xffffff;
    const auto other_method = close_linked_method_spec(source, from, other, target, to).method_token & 0xffffff;
    check(named_method != other_method);
    auto duplicate = target.bytes();
    const auto index = to.get(6, named_method, 4);
    const auto offset = to.offset(6, other_method, 4);
    check(index <= 0xffff && to.offset(6, other_method, 5) == offset + 2);
    duplicate[offset] = static_cast<uint8_t>(index);
    duplicate[offset + 1] = static_cast<uint8_t>(index >> 8);
    const PeView changed(duplicate);
    const Tables changed_tables(changed);
    rejects(4, [&] { close_linked_method_spec(source, from, named, changed, changed_tables); });
    rejects(3, [&] { close_linked_method_spec(source, to, value, target, to); });
    rejects(3, [&] { close_linked_method_spec(source, from, value, target, from); });
    rejects(5, [&] { close_linked_method_spec(source, from, own, target, to); });
    rejects(5, [&] { close_method_spec(source, from, value); });
    std::cout << "linked accepted=" << accepted << " rejected=" << rejected
              << " local member=" << local << " i32 projected=" << projected << " negative cases=18\n";
    compare_slots(source, from, target, to, prefix, framework);
    compare_signature_arrays(source, from, target, to, catalog, prefix);
    compare_contracts(source, from, target, to, prefix);
    compare_corelib(prefix);
    compare_collections(source, from, target, to, prefix);
    compare_mixed(source, from, prefix);
    compare_hierarchy(source, from, prefix, false);
    compare_hierarchy(source, from, prefix, true);
}

void compare_calls(const PeView& pe, const Tables& tables, std::istream& oracle) {
    std::string site;
    uint32_t spec, expected, direct = 0, typed = 0, pair = 0;
    size_t accepted = 0, rejected = 0;
    std::vector<TypeNode> pair_types, pair_methods;
    while (oracle >> site >> spec) {
        const std::vector<TypeNode> types{read_expression(oracle, tables)};
        const std::vector<TypeNode> methods{read_expression(oracle, tables)};
        check(static_cast<bool>(oracle >> expected));
        if (site == "Direct") direct = spec;
        if (site == "Typed") typed = spec;
        if (site == "Pair" && expected) {
            pair = spec;
            pair_types = types;
            pair_methods = methods;
        }
        try {
            const auto result = close_method_spec(pe, tables, spec, types, methods);
            if (!expected) {
                std::cerr << "unexpected call " << site << " row " << accepted + rejected + 1 << '\n';
                throw std::runtime_error("closed an invalid MethodSpec");
            }
            uint32_t method = 0, owner = 0, type_count = 0, method_count = 0;
            check(static_cast<bool>(oracle >> method >> owner >> type_count >> method_count));
            check(result.method_token == method && result.declaring_type == owner && result.origin.token == spec);
            const auto original = read_method_spec(pe, tables, spec, {1, 1});
            check(result.origin.mvid == original.origin.mvid &&
                  result.origin.signature.offset == original.origin.signature.offset &&
                  result.origin.signature.size == original.origin.signature.size);
            check(result.declaring_arguments.size() == type_count && result.arguments.size() == method_count);
            for (const auto& node : result.declaring_arguments) same_expression(node, read_expression(oracle, tables));
            for (const auto& node : result.arguments) same_expression(node, read_expression(oracle, tables));
            ++accepted;
        } catch (const ParseError& error) {
            if (expected || error.status != 5) {
                std::cerr << "call " << site << " row " << accepted + rejected + 1 << '\n';
                throw;
            }
            ++rejected;
        }
    }
    check(oracle.eof() && accepted && rejected && accepted + rejected == 3872 + 6 * 16 * 16 && direct && typed && pair);
    std::cout << "calls resolved=" << accepted << " rejected=" << rejected << '\n';
    rejects(3, [&] { close_method_spec(pe, tables, direct); });
    rejects(3, [&] { close_method_spec(pe, tables, typed, {}, pair_methods); });
    rejects(7, [&] { close_method_spec(pe, tables, direct, {}, std::vector<TypeNode>(65)); });
    TypeNode open;
    open.kind = ElementType::MethodVar;
    rejects(5, [&] { close_method_spec(pe, tables, direct, {}, {open}); });
    const auto original = read_method_spec(pe, tables, pair, {1, 1});
    const auto resolved = close_method_spec(pe, tables, pair, pair_types, pair_methods);
    check(original.method_token >> 24 == 10 && resolved.method_token >> 24 == 6);
    const auto member = original.method_token & 0xffffff;
    const auto parent = tables.get(10, member, 0);
    check((parent & 7) == 4);
    const auto mutate = [&](size_t at, uint32_t value, int32_t status) {
        auto bytes = pe.bytes();
        check(value <= 0xffff);
        bytes[at] = static_cast<uint8_t>(value);
        bytes[at + 1] = static_cast<uint8_t>(value >> 8);
        const PeView changed(bytes);
        const Tables view(changed);
        rejects(status, [&] { close_method_spec(changed, view, pair, pair_types, pair_methods); });
    };
    const uint32_t row = resolved.method_token & 0xffffff;
    const uint32_t owner = resolved.declaring_type & 0xffffff;
    const uint32_t first = tables.get(2, owner, 5);
    const uint32_t sibling = first == row ? first + 1 : first;
    check(tables.get(6, row, 3) == tables.get(6, sibling, 3));
    mutate(tables.offset(6, sibling, 4), tables.get(6, row, 4), 4);
    mutate(tables.offset(10, member, 1), tables.get(2, owner, 1), 4);
    mutate(tables.offset(10, member, 0), (1u << 3) | 1u, 5);
    const auto type = tables.blob(tables.get(27, parent >> 3, 0));
    check(type.size > 2 && pe.bytes()[type.offset + 1] == 0x12);
    mutate(type.offset, 0x1115, 3);
    std::cout << "call negative cases=8\n";
}

void check_variance_scope(const PeView& pe, const Tables& tables, uint32_t owner) {
    uint32_t type = 0;
    for (uint32_t rid = 1; rid <= tables.count(1); ++rid) {
        if (tables.string(tables.get(1, rid, 1)) == "Comparison`1" &&
            tables.string(tables.get(1, rid, 2)) == "System") type = rid;
    }
    check(type != 0);
    const auto scope = tables.get(1, type, 0);
    check((scope & 3) == 2);
    const auto ref = scope >> 2;
    const auto name = tables.get(35, ref, 6);
    const auto culture = tables.offset(35, ref, 7);
    const auto token = tables.blob(tables.get(35, ref, 5));
    const auto strings = pe.stream("#Strings").offset;
    check(tables.string(name) == "System.Runtime" && name <= 0xffffu && token.size == 8);
    const auto validate = [&](const PeView& view, const Tables& rows) {
        validate_generic_constraints(view, rows, owner, {argument(rows, -3)});
    };
    for (size_t offset : {strings + name, tables.offset(35, ref, 0), culture,
                          tables.offset(35, ref, 4) + 1, token.offset, strings + tables.get(1, type, 2)}) {
        auto bytes = pe.bytes();
        if (offset == culture) {
            bytes.at(offset) = static_cast<uint8_t>(name);
            bytes.at(offset + 1) = static_cast<uint8_t>(name >> 8);
        } else {
            bytes.at(offset) ^= 1;
        }
        const PeView other(bytes);
        const Tables rows(other);
        check(rejects(5, [&] { validate(other, rows); }) != 0);
        validate(pe, tables);
    }
}

void compare_variance(const PeView& pe, const Tables& tables, std::istream& oracle) {
    std::string name;
    uint32_t owner, expected, arity;
    size_t accepted = 0, rejected = 0, checked_scope = 0;
    while (oracle >> name >> owner >> expected >> arity) {
        check((owner >> 24) == 2 && tables.string(tables.get(2, owner & 0xffffffu, 1)) == name);
        check(arity > 0 && arity <= 3);
        auto bytes = pe.bytes();
        bool variant = false;
        for (uint32_t i = 0; i < arity; ++i) {
            size_t offset = 0;
            uint32_t flags = 0;
            check((oracle >> offset >> flags) && offset < bytes.size() && bytes[offset] == 0 && flags <= 2);
            bytes[offset] = static_cast<uint8_t>(flags);
            variant = variant || flags != 0;
        }
        const PeView changed(bytes);
        const Tables view(changed);
        bool loaded = true;
        try {
            validate_generic_constraints(changed, view, owner, std::vector<TypeNode>(arity, argument(view, -3)));
        } catch (const ParseError& error) {
            if (expected || error.status != 3) {
                std::cerr << "variance rejected " << name << " row=" << accepted + rejected + 1 << '\n';
                throw;
            }
            loaded = false;
        }
        if (loaded != (expected != 0)) {
            std::cerr << "variance mismatch " << name << " row=" << accepted + rejected + 1 << '\n';
            throw std::runtime_error("TypeLoadException mismatch");
        }
        if (loaded && variant && name == "ComparisonResult`1") {
            check_variance_scope(changed, view, owner);
            ++checked_scope;
        }
        if (loaded) ++accepted;
        else ++rejected;
    }
    // Layered.cs and TupleBounds.cs add six one-slot and two two-slot declarations.
    check(oracle.eof() && accepted && rejected && accepted + rejected == 192 + 6 * 3 + 2 * 9 && checked_scope == 1);
    std::cout << "variance types loaded=" << accepted << " rejected=" << rejected
              << " scope mismatches=6 recovered=6\n";
}

void closed_negatives(const PeView& pe, const Tables& tables) {
    const auto find = [&](uint32_t table, size_t column, std::string_view name) {
        for (uint32_t row = 1; row <= tables.count(table); ++row) {
            if (tables.string(tables.get(table, row, column)) == name) return (table << 24) | row;
        }
        throw std::runtime_error("missing constraint fixture token");
    };
    const auto accept = find(6, 3, "Accept");
    const auto ordinary = find(6, 3, "Check");
    const auto relate = find(6, 3, "Relate");
    const auto only = find(2, 1, "OnlyParent`1");
    const auto parent = argument(tables, static_cast<int32_t>(find(2, 1, "Parent")));
    const auto text = argument(tables, -2);
    const auto generic = [&](uint32_t token, const TypeNode& arg) {
        TypeNode node;
        node.kind = ElementType::GenericInst;
        node.children = {argument(tables, static_cast<int32_t>(token)), arg};
        return node;
    };
    {
        const auto token = find(1, 1, "ValueTuple`2");
        const auto row = token & 0xffffffu;
        const auto name = tables.offset(1, row, 1);
        const auto scope = tables.get(1, row, 0);
        check((scope & 3) == 2);
        const auto key = tables.blob(tables.get(35, scope >> 2, 5));
        check(key.size == 8);
        auto pair_type = generic(token, text);
        pair_type.file_offset = name;
        auto validate = [&] { validate_generic_constraints(pe, tables, ordinary, {pair_type}); };
        pair_type.children.push_back(text);
        check(rejects(3, validate) == name); // CLASS instead of VALUETYPE
        pair_type.children.front().kind = ElementType::ValueType;
        validate();
        pair_type.children.pop_back();
        check(rejects(3, validate) == name);
        pair_type.children.push_back(text);
        const auto strings = pe.stream("#Strings").offset;
        const auto suffix = strings + tables.get(1, row, 1) + std::string_view("ValueTuple`").size();
        const auto damaged = [&](size_t at, uint8_t replacement, size_t expected) {
            auto bytes = pe.bytes();
            bytes.at(at) = replacement;
            const PeView changed(bytes);
            const Tables view(changed);
            check(rejects(5, [&] { validate_generic_constraints(changed, view, ordinary, {pair_type}); }) == expected);
            validate();
        };
        damaged(suffix, '0', name);
        damaged(suffix, '9', name);
        damaged(suffix, 'X', name);
        damaged(strings + tables.get(1, row, 2), 'Z', name);
        damaged(tables.offset(35, scope >> 2, 0), 9, tables.offset(1, row, 0));
        damaged(key.offset, static_cast<uint8_t>(pe.bytes()[key.offset] ^ 1), tables.offset(1, row, 0));
        std::cout << "tuple kind/arity=2 identity mismatches=6 recovered=6\n";
    }
    const auto delegate_limit = [&](std::string_view name, size_t arity) {
        const auto token = find(1, 1, name);
        const auto row = token & 0xffffffu;
        const auto at = tables.offset(1, row, 1);
        TypeNode node = generic(token, text);
        node.file_offset = at;
        node.children.resize(arity + 1, text);
        const auto validate = [&] { validate_generic_constraints(pe, tables, ordinary, {node}); };
        validate();
        node.children.pop_back();
        check(rejects(3, validate) == at);
        node.children.push_back(text);
        node.children.push_back(text);
        check(rejects(3, validate) == at);
        node.children.pop_back();

        // Reject a leading zero, a non-digit and the next arity, even
        // though each TypeRef still points at the right framework.
        const auto last = pe.stream("#Strings").offset + tables.get(1, row, 1) + name.size() - 1;
        for (const char replacement : {'0', 'x', static_cast<char>(name.back() + 1)}) {
            auto bytes = pe.bytes();
            bytes.at(replacement == '0' ? last - 1 : last) = static_cast<uint8_t>(replacement);
            const PeView changed(bytes);
            const Tables view(changed);
            check(rejects(5, [&] { validate_generic_constraints(changed, view, ordinary, {node}); }) == at);
            validate();
        }
    };
    delegate_limit("Action`16", 16);
    delegate_limit("Func`17", 17);
    std::cout << "framework delegate bounds=2 arity mismatches=4 invalid names=6 recovered=6\n";
    TypeNode closed;
    for (uint32_t row = 1; row <= tables.count(43); ++row) {
        if (tables.get(43, row, 0) != (accept & 0xffffffu) * 2) continue;
        const auto spec = read_method_spec(pe, tables, 0x2b000000u | row);
        validate_generic_constraints(pe, tables, spec.method_token, spec.arguments);
        check(spec.arguments.size() == 1);
        closed = spec.arguments.front();
    }
    check(closed.kind == ElementType::GenericInst && closed.children.size() == 2);
    rejects(5, [&] { validate_generic_constraints(pe, tables, relate, {parent}); });
    rejects(3, [&] { validate_generic_method_constraints(pe, tables, relate, {}, {parent}); });
    rejects(5, [&] { validate_generic_method_constraints(pe, tables, relate, {text}, {text}); });
    rejects(5, [&] { validate_generic_constraints(pe, tables, ordinary, {generic(only, text)}); });
    rejects(3, [&] { validate_generic_constraints(pe, tables, ordinary, {closed.children.front()}); });
    TypeNode open;
    open.kind = ElementType::MethodVar;
    rejects(5, [&] { validate_generic_constraints(pe, tables, ordinary, {generic(only, open)}); });
    TypeNode array;
    array.kind = ElementType::SzArray;
    rejects(3, [&] { validate_generic_constraints(pe, tables, ordinary, {array}); });
    array.children = {text};
    validate_generic_constraints(pe, tables, ordinary, {array});
    array.rank = 1;
    rejects(3, [&] { validate_generic_constraints(pe, tables, ordinary, {array}); });
    array.rank = 0;
    array.children = {argument(tables, static_cast<int32_t>(find(2, 1, "StackData")))};
    rejects(5, [&] { validate_generic_constraints(pe, tables, ordinary, {array}); });
    array.children = {argument(tables, -1)};
    TypeNode nested = array;
    nested.children = {array};
    validate_generic_constraints(pe, tables, ordinary, {nested});
    nested.kind = ElementType::Array;
    rejects(3, [&] { validate_generic_constraints(pe, tables, ordinary, {nested}); });
    TypeNode deep = parent;
    const auto source = find(2, 1, "ISource`1");
    for (int i = 0; i < 64; ++i) deep = generic(source, deep);
    rejects(7, [&] { validate_generic_constraints(pe, tables, ordinary, {deep}); });
    const auto mutate = [&](size_t at, uint8_t value) {
        auto bytes = pe.bytes();
        bytes[at] = value;
        const PeView changed(bytes);
        const Tables view(changed);
        rejects(3, [&] { validate_generic_constraints(changed, view, ordinary, {closed}); });
    };
    const uint32_t mid = closed.children[0].type_token & 0xffffff;
    const uint32_t base = tables.get(2, mid, 3);
    check((base & 3) == 2);
    const auto blob = tables.blob(tables.get(27, base >> 2, 0));
    check(blob.size >= 2 && pe.bytes()[blob.offset + blob.size - 2] == 0x13);
    mutate(blob.offset + blob.size - 1, 1); // !1 in a one-parameter base
    uint32_t param = 0;
    for (uint32_t row = 1; row <= tables.count(42); ++row) {
        if (tables.get(42, row, 2) == mid << 1) param = row;
    }
    check(param != 0);
    mutate(tables.offset(42, param, 1), 1); // variant class
    std::cout << "constructed MethodSpec=1 negative cases=13\n";
}

void negatives(const PeView& pe, const Tables& tables) {
    uint32_t scalar = 0, derived = 0, parent = 0, marker = 0, dependent = 0, root = 0, child = 0;
    for (uint32_t row = 1; row <= tables.count(6); ++row) {
        const auto name = tables.string(tables.get(6, row, 3));
        if (name == "Scalar") scalar = 0x06000000u | row;
        if (name == "Derived") derived = 0x06000000u | row;
        if (name == "Marker") marker = 0x06000000u | row;
        if (name == "Dependent") dependent = 0x06000000u | row;
    }
    for (uint32_t row = 1; row <= tables.count(2); ++row) {
        if (tables.string(tables.get(2, row, 1)) == "Parent" && !tables.get(2, row, 2)) parent = row;
        if (tables.string(tables.get(2, row, 1)) == "IRoot") root = row;
        if (tables.string(tables.get(2, row, 1)) == "IChild") child = row;
    }
    check(scalar && derived && parent && marker && dependent && root && child);
    uint32_t tested = 0;
    for (uint32_t row = 1; row <= tables.count(43); ++row) {
        if (tables.get(43, row, 0) != (scalar & 0xffffffu) * 2) continue;
        const auto spec = read_method_spec(pe, tables, 0x2b000000u | row, {1, 1});
        if (spec.arguments.front().kind == ElementType::MethodVar) continue;
        const auto closed = close_method_spec(pe, tables, spec.origin.token);
        check(closed.arguments.size() == 1 && closed.arguments.front().kind == ElementType::I4);
        ++tested;
    }
    check(tested == 1);
    const std::vector<TypeNode> args{argument(tables, -1)};
    const auto copy = pe.bytes();
    const PeView other(copy);
    rejects(3, [&] { validate_generic_constraints(other, tables, scalar, args); });
    rejects(3, [&] { validate_generic_constraints(pe, tables, 0x06000000, args); });
    rejects(3, [&] { validate_generic_constraints(pe, tables, scalar, {}); });
    rejects(7, [&] { validate_generic_constraints(pe, tables, scalar, std::vector<TypeNode>(65)); });
    auto mutate = [&](size_t offset, uint8_t byte, uint32_t owner, std::vector<TypeNode> types, int32_t status) {
        auto bytes = pe.bytes();
        bytes[offset] = byte;
        const PeView changed(bytes);
        const Tables view(changed);
        rejects(status, [&] { validate_generic_constraints(changed, view, owner, types); });
    };
    uint32_t param = 0;
    for (uint32_t row = 1; row <= tables.count(42); ++row) {
        if (tables.get(42, row, 2) == ((scalar & 0xffffffu) << 1 | 1u)) param = row;
    }
    check(param != 0);
    mutate(tables.offset(42, param, 0), 1, scalar, args, 3);
    mutate(tables.offset(42, param, 1), 12, scalar, args, 3);
    mutate(tables.offset(42, param, 1), 4, scalar, args, 5);
    const auto runtime = tables.get(1, tables.get(2, parent, 3) >> 2, 0) >> 2;
    mutate(tables.offset(35, runtime, 0), 9, scalar, args, 5);
    check(parent < 64);
    mutate(tables.offset(2, parent, 3), static_cast<uint8_t>(parent << 2), derived,
           {argument(tables, static_cast<int32_t>(0x02000000u | parent))}, 3);
    uint32_t cycles = 0;
    for (uint32_t row = 1; row <= tables.count(9); ++row) {
        if (tables.get(9, row, 0) != child || tables.get(9, row, 1) != root << 2) continue;
        check(root < 256 && child < 256);
        mutate(tables.offset(9, row, 0), static_cast<uint8_t>(root), marker,
               {argument(tables, static_cast<int32_t>(0x02000000u | root))}, 3);
        ++cycles;
    }
    for (uint32_t row = 1; row <= tables.count(44); ++row) {
        const auto gp = tables.get(44, row, 0);
        if (tables.get(42, gp, 2) != ((dependent & 0xffffffu) << 1 | 1u)) continue;
        const auto encoded = tables.get(44, row, 1);
        check((encoded & 3) == 2);
        const auto blob = tables.blob(tables.get(27, encoded >> 2, 0));
        check(blob.size == 2 && pe.bytes()[blob.offset] == 0x1e && pe.bytes()[blob.offset + 1] == 1);
        mutate(blob.offset + 1, 0, dependent, {args[0], args[0]}, 3);
        ++cycles;
    }
    check(cycles == 2);
    std::cout << "closed MethodSpec=" << tested << " negative cases=11\n";
}

}  // namespace

int main(int argc, char** argv) try {
    if (argc != 3 && argc != 4) return 2;
    std::ifstream input(argv[1], std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
    const PeView pe(bytes);
    const Tables tables(pe);
    if (argc == 3 && std::string_view(argv[2]) == "--factory") {
        verify_exception_factory(pe, tables);
        return 0;
    }
    if (argc == 4) {
        std::ifstream library(argv[2], std::ios::binary);
        const std::vector<uint8_t> target_bytes(std::istreambuf_iterator<char>{library}, {});
        const PeView target(target_bytes);
        const Tables to(target);
        compare_linked(pe, tables, target, to, argv[3]);
        return 0;
    }
    std::ifstream oracle(argv[2]);
    compare(pe, tables, oracle);
    std::ifstream shapes(std::string(argv[2]) + ".shapes");
    compare_shapes(pe, tables, shapes, 11214);
    std::ifstream arrays(std::string(argv[2]) + ".arrays");
    compare_shapes(pe, tables, arrays, 72 * 72);
    std::ifstream cursors(std::string(argv[2]) + ".cursors");
    compare_shapes(pe, tables, cursors, 10 * (12 * 4 + 2));
    std::ifstream items(std::string(argv[2]) + ".items");
    compare_shapes(pe, tables, items, 9 * 5 * 9 * 7);
    std::ifstream sets(std::string(argv[2]) + ".sets");
    compare_shapes(pe, tables, sets, 9 * 4 * 9 * 5);
    std::ifstream framework(std::string(argv[2]) + ".framework");
    compare_shapes(pe, tables, framework, 69 * 69);
    std::ifstream stack_bounds(std::string(argv[2]) + ".stackbounds");
    compare_shapes(pe, tables, stack_bounds, 18 * 7 * 13);
    std::ifstream stack_slots(std::string(argv[2]) + ".stackslots");
    compare_shapes(pe, tables, stack_slots, 12 * 2 + 4 * 4);
    std::ifstream layered(std::string(argv[2]) + ".layered");
    compare_shapes(pe, tables, layered, 59 * (59 + 2 + 6 * 2));
    std::ifstream tuples(std::string(argv[2]) + ".tuples");
    compare_shapes(pe, tables, tuples, 40 * (5 + 5 * 40));
    std::ifstream rest(std::string(argv[2]) + ".rest");
    compare_shapes(pe, tables, rest, 9 * 2);
    std::ifstream variance(std::string(argv[2]) + ".variance");
    compare_variance(pe, tables, variance);
    std::ifstream calls(std::string(argv[2]) + ".calls");
    compare_calls(pe, tables, calls);
    verify_exception_factory(pe, tables);
    std::ifstream failures(std::string(argv[2]) + ".calls.exceptions");
    compare(pe, tables, failures, 8);
    negatives(pe, tables);
    closed_negatives(pe, tables);
    return 0;
} catch (const ParseError& error) {
    std::cerr << error.status << " at " << error.offset << " " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
