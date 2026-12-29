#include "metadata/method_identity.h"

#include "metadata/linked_generic.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace meta = novaclr::metadata;
namespace fs = std::filesystem;
constexpr uint32_t rid_mask = 0x00ffffff;

void check(bool passed, const char* message) {
    if (!passed) {
        throw std::runtime_error(message);
    }
}

std::vector<uint8_t> read_bytes(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Cannot open " + path.string());
    }
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

struct Module {
    explicit Module(const fs::path& path) : bytes(read_bytes(path)), pe(bytes) {}
    Module(const Module&) = delete;
    Module& operator=(const Module&) = delete;

    const std::vector<uint8_t> bytes;
    const meta::PeView pe;
    // Several modules are live at once. Keep their layouts off the Wasm32 stack.
    const std::unique_ptr<const meta::Tables> table_storage = std::make_unique<const meta::Tables>(pe);
    const meta::Tables& tables = *table_storage;
};

struct LoadedModule {
    explicit LoadedModule(const Module& source)
        : image(meta::parse_image(source.bytes.data(), source.bytes.size())),
          pe(image.bytes), tables(pe) {}
    const meta::Image image;
    const meta::PeView pe;
    const meta::Tables tables;
};

std::string mvid(const std::array<uint8_t, 16>& bytes) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const auto byte : bytes) {
        result += hex[byte >> 4];
        result += hex[byte & 15];
    }
    return result;
}

std::string arguments(const std::vector<meta::TypeNode>& args) {
    std::string result;
    for (const auto& arg : args) {
        switch (arg.kind) {
        case meta::ElementType::I4: result += 'I'; break;
        case meta::ElementType::String: result += 'S'; break;
        case meta::ElementType::SzArray:
            check(arg.children.size() == 1, "invalid array argument");
            result += "[" + arguments(arg.children) + "]";
            break;
        default: throw std::runtime_error("unexpected closed argument");
        }
    }
    return result.empty() ? "-" : result;
}

template<class F>
void expect_rejection(int32_t status, F action, const char* message) {
    try {
        action();
    } catch (const meta::ParseError& error) {
        if (error.status != status || !error.reason || !*error.reason) {
            throw;
        }
        return;
    }
    throw std::runtime_error(message);
}

bool same_method(const meta::MethodBinding& a, const meta::MethodBinding& b) {
    return a.member_token == b.member_token && a.method_token == b.method_token &&
           a.referenced_type == b.referenced_type && a.declaring_type == b.declaring_type &&
           a.target_mvid == b.target_mvid;
}

// A context adapter gives distinct module keys to two loads of the same
// dependency. The actual names, TypeDef RIDs and MVID are unchanged.
struct Scope {
    meta::AssemblyCatalog catalog;
    size_t from;
    size_t to;
    size_t left;
    bool isolated;
    uint32_t platform;

    static meta::ResolvedType lookup(void* user, bool target, uint32_t ref, std::string_view type) {
        const auto& scope = *static_cast<const Scope*>(user);
        if (target && ref && ref == scope.platform) {
            throw meta::ParseError{5, 0, "unloaded platform reference"};
        }
        auto resolved = scope.catalog.resolve(target ? scope.to : scope.from, ref, type);
        const bool separate = scope.isolated && target && resolved.module == scope.left;
        resolved.module = resolved.module * 2 + (separate ? 1 : 0);
        return resolved;
    }
};

void check_context(const Module& caller, const Module& target, uint32_t token,
                   const meta::MethodBinding& direct) {
    const Module left("Left.dll"), right("Right.dll");
    Scope scope{};
    scope.from = scope.catalog.add(caller.pe, caller.tables);
    scope.to = scope.catalog.add(target.pe, target.tables);
    scope.left = scope.catalog.add(left.pe, left.tables);
    scope.catalog.add(right.pe, right.tables);
    for (uint32_t row = 1; row <= target.tables.count(35); ++row) {
        if (target.tables.string(target.tables.get(35, row, 6)) == "System.Runtime") scope.platform = row;
    }
    check(scope.platform != 0, "missing platform leaf");
    const meta::MethodTypeResolver resolver{&scope, scope.from * 2, scope.to * 2, &Scope::lookup};
    const auto bind = [&] {
        return meta::resolve_method_identity(caller.pe, caller.tables, token,
                                              target.pe, target.tables, resolver);
    };
    const meta::MethodSignatureReader from(caller.pe, caller.tables), to(target.pe, target.tables);
    const auto indexed = [&] { return meta::resolve_method_identity(from, token, to, resolver); };
    check(same_method(bind(), direct), "shared type failed to bind");
    check(same_method(indexed(), direct), "indexed shared type failed to bind");
    scope.isolated = true;
    expect_rejection(4, bind, "same name and MVID crossed a context boundary");
    expect_rejection(4, indexed, "signature indexes retained a stale context binding");
    scope.isolated = false;
    check(same_method(bind(), direct), "failed to recover shared type");
    check(same_method(indexed(), direct), "indexed binding failed to recover shared type");

    // Only a deliberately selected signature-only comparison may equate
    // missing external names. An ambiguous loaded reference must still fail.
    meta::AssemblyCatalog catalog;
    catalog.add(target.pe, target.tables);
    const auto symbolic = [&](bool allow) {
        return meta::resolve_method_identity(caller.pe, caller.tables, token,
                                             target.pe, target.tables, &catalog, {}, allow);
    };
    expect_rejection(4, [&] { symbolic(false); }, "strict lookup accepted unloaded signature");
    check(same_method(symbolic(true), direct), "unloaded external identity was lost");
    catalog.add(left.pe, left.tables);
    catalog.add(right.pe, right.tables);
    check(same_method(symbolic(false), direct), "strict lookup failed after explicit load");
    catalog.add(left.pe, left.tables);
    expect_rejection(4, [&] { symbolic(true); }, "symbolic lookup hid duplicate assembly");
}

void check_same_mvid(const Module& caller, uint32_t token) {
    const Module first("first/Api.dll"), second("second/Api.dll");
    check(first.bytes.size() == second.bytes.size() && first.bytes != second.bytes,
          "same-MVID fixtures must differ at equal length");
    check(meta::read_assembly_identity(first.pe, first.tables) ==
          meta::read_assembly_identity(second.pe, second.tables), "fixture assembly identities");
    const auto direct = [&](const Module& target) {
        return meta::resolve_method_identity(caller.pe, caller.tables, token, target.pe, target.tables);
    };
    const auto a = direct(first);
    const auto b = direct(second);
    check(a.target_mvid == b.target_mvid && a.declaring_type == b.declaring_type &&
          a.method_token == 0x06000001u && b.method_token == 0x06000002u, "same-MVID controls");

    meta::AssemblyCatalog catalog;
    const auto loaded = meta::parse_image(first.bytes.data(), first.bytes.size());
    const meta::PeView registered(loaded.bytes);
    const meta::Tables tables(registered);
    expect_rejection(3, [&] { catalog.add(first.pe, first.tables, &loaded); }, "wrong owner accepted");
    check(catalog.add(registered, tables, &loaded) == 0, "failed registration published an image");
    check(catalog.has_simple_name("aPi") && !catalog.has_simple_name("Ap") &&
          !catalog.has_simple_name("Api2"), "simple name presence check");
    const meta::MethodSignatureReader source(caller.pe, caller.tables);
    const meta::MethodSignatureReader copy(first.pe, first.tables);
    const meta::MethodSignatureReader wrong(second.pe, second.tables);
    const auto bind = [&](const meta::MethodSignatureReader& target) {
        return meta::resolve_method_identity(source, token, target, catalog);
    };
    check(same_method(bind(copy), a), "identical bytes loaded in a new view");
    expect_rejection(4, [&] { bind(wrong); }, "same MVID bypassed target ownership");
    expect_rejection(4, [&] {
        meta::resolve_method_identity(wrong, token, copy, catalog);
    }, "same MVID bypassed source ownership");
    check(same_method(bind(copy), a), "same-MVID mismatch damaged catalog");
}

void check_views(const Module& caller, uint32_t token, const meta::MethodBinding& direct) {
    const Module first("first/Api.dll"), second("second/Api.dll");
    check(caller.bytes.size() > first.bytes.size(), "caller must exceed remaining snapshot budget");
    const auto limit = first.bytes.size() * 2;
    auto catalog = [&] {
        const Module temporary("first/Api.dll");
        meta::AssemblyCatalog local(limit);
        expect_rejection(3, [&] { local.add_view(temporary.pe, caller.tables); }, "mismatched snapshot");
        check(local.add_view(temporary.pe, temporary.tables) == 0, "invalid first view index");
        check(&local.open(0).pe.bytes() != &temporary.bytes, "temporary bytes borrowed");
        return local;
    }();
    const auto& stable = catalog.open(0);
    check(stable.pe.bytes() == first.bytes && stable.tables.belongs_to(stable.pe),
          "temporary source not retained");
    check(catalog.find(first.pe, first.tables) == 0, "identical snapshot lookup");
    expect_rejection(4, [&] { catalog.find(second.pe, second.tables); }, "stale snapshot lookup");
    expect_rejection(4, [&] { catalog.open(SIZE_MAX); }, "unchecked view index");
    expect_rejection(7, [&] { catalog.add_view(caller.pe, caller.tables); }, "unbounded snapshot");
    expect_rejection(4, [&] { catalog.open(1); }, "failed snapshot published a view");
    auto copy = catalog;
    check(copy.add_view(second.pe, second.tables) == 1, "retry at exact snapshot limit");
    check(copy.open(1).pe.bytes() == second.bytes, "copied catalog lost second view");
    expect_rejection(7, [&] { copy.add_view(first.pe, first.tables); }, "copied budget reset");
    expect_rejection(4, [&] { catalog.open(1); }, "copy published in original");
    check(catalog.add(caller.pe, caller.tables) == 1, "index-only registration after refusal");
    expect_rejection(4, [&] { catalog.open(1); }, "index-only registration borrowed bytes");
    check(&stable == &catalog.open(0) && stable.pe.bytes() == first.bytes, "view invalidated on append");
    check(meta::resolve_method_identity(caller.pe, caller.tables, token, stable.pe, stable.tables,
                                        &catalog).method_token == 0x06000001u, "snapshot resolution");

    std::weak_ptr<const LoadedModule> lifetime;
    {
        const auto retained = [&] {
            meta::AssemblyCatalog registry(0);
            const auto source = std::make_shared<const LoadedModule>(Module("normal/Api.dll"));
            lifetime = source;
            std::shared_ptr<const LoadedModule> empty;
            expect_rejection(3, [&] { registry.add_view(empty); }, "null owner accepted");
            const std::shared_ptr<const LoadedModule> alias(empty, source.get());
            expect_rejection(3, [&] { registry.add_view(alias); }, "ownerless alias accepted");
            expect_rejection(7, [&] { registry.add_view(first.pe, first.tables); }, "zero budget accepted copy");
            check(registry.add_view(source, &source->image) == 0, "failed owner registration published");
            check(&registry.open(0).pe == &source->pe && &registry.open(0).tables == &source->tables,
                  "shared registry copied its views");
            return registry.open(0);
        }();
        check(!lifetime.expired(), "copied view lost its owner");
        check(same_method(meta::resolve_method_identity(caller.pe, caller.tables, token,
                                                        retained.pe, retained.tables), direct),
              "copied registry view failed to resolve");
    }
    check(lifetime.expired(), "registered owner leaked");
}

void check_catalog(const Module& caller, const Module& target, uint32_t token,
                   const meta::MethodBinding& direct) {
    const Module reordered("reordered/Api.dll"), moved("forwarded/Moved.dll");
    meta::AssemblyCatalog catalog;
    catalog.add(caller.pe, caller.tables);
    catalog.add(target.pe, target.tables);
    const auto bind = [&](const Module& module) {
        return meta::resolve_method_identity(caller.pe, caller.tables, token,
                                              module.pe, module.tables, &catalog);
    };
    expect_rejection(3, [&] {
        meta::resolve_method_identity(caller.pe, target.tables, token, target.pe, target.tables);
    }, "mixed PE and table views");
    expect_rejection(4, [&] {
        meta::resolve_method_identity(caller.pe, caller.tables, token, moved.pe, moved.tables);
    }, "wrong assembly accepted without facade");
    expect_rejection(4, [&] { bind(reordered); }, "unregistered implementation MVID");
    check(same_method(bind(target), direct), "catalog binding did not recover");
    catalog.add(reordered.pe, reordered.tables);
    expect_rejection(4, [&] { bind(target); }, "ambiguous catalog accepted");
}

// The unmodified DLL has 65 classes. The CLR resolves the oldest declaration.
// NovaCLR accepts 64 levels, so skip one in an independent copy for the boundary.
void check_hierarchy(const Module& caller, uint32_t token) {
    const Module chain("hierarchy/Api.dll");
    const auto& tables = chain.tables;
    const auto last = tables.count(2);
    check(last == 66 && tables.count(6) == 2, "hierarchy shape changed");
    const auto bind = [&](const std::vector<uint8_t>& bytes) {
        const meta::PeView pe(bytes);
        const meta::Tables view(pe);
        return meta::resolve_method_identity(caller.pe, caller.tables, token, pe, view);
    };
    const auto write = [&](std::vector<uint8_t>& bytes, size_t table, uint32_t row, uint32_t value) {
        const auto at = tables.offset(table, row, 3);
        check(tables.offset(table, row, 4) == at + 2 && value <= 0xffff, "expected a short fixture index");
        bytes.at(at) = static_cast<uint8_t>(value);
        bytes.at(at + 1) = static_cast<uint8_t>(value >> 8);
    };
    const auto reject = [&](const std::vector<uint8_t>& bytes, int32_t status, size_t offset) {
        try {
            bind(bytes);
        } catch (const meta::ParseError& error) {
            if (error.status != status || error.offset != offset || !error.reason || !*error.reason) throw;
            return;
        }
        throw std::runtime_error("invalid hierarchy accepted");
    };
    const auto edge = tables.offset(2, 3, 3);
    reject(chain.bytes, 7, edge);
    auto valid = chain.bytes;
    write(valid, 2, last, (last - 2) << 2);
    const auto first = bind(valid);
    check(first.referenced_type == (0x02000000u | last) && first.declaring_type == 0x02000002u &&
          first.method_token == 0x06000001u && first.declaring_arguments.empty(), "wrong inherited method");
    auto cycle = valid;
    write(cycle, 2, 3, last << 2);
    reject(cycle, 3, edge);
    auto duplicate = valid;
    write(duplicate, 6, 2, tables.get(6, 1, 3));
    const auto& from = caller.tables;
    reject(duplicate, 4, from.blob(from.get(10, token & rid_mask, 2)).offset);
    check(same_method(bind(valid), first), "hierarchy rejection changed subsequent lookup");
}

void check_inherited_site(const Module& caller, const Module& target, std::string_view name,
                          const meta::ByteReader& code, meta::FileRange il) {
    check(il.size == 7 && code.read8(il.offset) == 2 && code.read8(il.offset + 6) == 0x2a &&
          code.read8(il.offset + 1) == (name == "Create" ? 0x73 : 0x28), "unexpected inheritance site");
    const auto token = code.read32(il.offset + 2);
    const auto bind = [&] {
        return meta::resolve_method_identity(caller.pe, caller.tables, token, target.pe, target.tables);
    };
    if (name == "Create") {
        expect_rejection(4, bind, "inherited constructor");
        return;
    }
    const auto binding = bind();
    const auto& to = target.tables;
    const auto owner = to.string(to.get(2, binding.declaring_type & rid_mask, 1));
    check(binding.referenced_type != binding.declaring_type, "missing declaring type projection");
    const auto close = [&] {
        return meta::close_linked_method_spec(caller.pe, caller.tables, token, target.pe, to);
    };
    if (name == "Guard") {
        check(owner == "MiddleService", "ignored nearest constrained declaration");
        expect_rejection(5, close, "continued lookup after a constraint failure");
        check(same_method(bind(), binding), "failed closure changed open declaration");
        return;
    }
    const auto closed = close();
    check(closed.referenced_type == binding.referenced_type && closed.declaring_type == binding.declaring_type &&
          closed.method_token == binding.method_token &&
          closed.arguments.empty() && binding.declaring_arguments.size() == 1, "incorrect projected definition");
    const auto& expr = binding.declaring_arguments.front();
    if (name == "Fixed") {
        check(owner == "ConstantBase`1" && expr.kind == meta::ElementType::I4 &&
              arguments(closed.declaring_arguments) == "I", "fixed base argument");
    } else {
        check(name == "VectorCall" && owner == "VectorBase`1" && expr.kind == meta::ElementType::SzArray &&
              expr.children.size() == 1 && expr.children[0].kind == meta::ElementType::Var &&
              expr.children[0].variable == 0 && arguments(closed.declaring_arguments) == "[I]",
              "vector base argument");
    }
}

struct NeighborSites {
    uint32_t instance = 0;
    uint32_t left = 0;
    uint32_t right = 0;
    uint32_t constructor = 0;
    uint32_t generic = 0;
    uint32_t closed_int = 0;
    uint32_t closed_text = 0;
    uint32_t type_first = 0;
    uint32_t method_first = 0;
    uint32_t left_array = 0;
    uint32_t right_array = 0;
    uint32_t left_holder = 0;
    uint32_t right_holder = 0;
};

// Keep the exact same immutable signature readers while varying the provider's
// bound edge to Left. A second live generation has identical PE bytes.
struct NeighborScopes {
    const meta::AssemblyCatalog& directory;
    std::map<size_t, const meta::MethodSignatureReader*> readers;
    size_t provider;
    size_t shared;
    size_t separate;
    bool isolated;

    static const meta::MethodSignatureReader& read(void* data, size_t slot) {
        return *static_cast<const NeighborScopes*>(data)->readers.at(slot);
    }

    static std::optional<meta::ResolvedType> resolve(void* data, size_t slot, uint32_t ref,
                                                      std::string_view type) {
        const auto& graph = *static_cast<const NeighborScopes*>(data);
        const auto& tables = read(data, slot).tables();
        if (!ref) throw std::runtime_error("unexpected local TypeRef in neighboring modules");
        if (tables.string(tables.get(35, ref, 6)) == "System.Runtime") return std::nullopt;
        auto definition = graph.directory.resolve(slot, ref, type);
        if (graph.isolated && slot == graph.provider && definition.module == graph.shared) {
            definition.module = graph.separate;
        }
        return definition;
    }
};

void check_neighbors(const Module& caller, const NeighborSites& sites) {
    check(sites.instance && sites.left && sites.right && sites.constructor && sites.generic,
          "missing neighboring-module call sites");
    const Module derived("neighbors/Api.dll"), parent("neighbors/Outside.dll");
    const Module left("Left.dll"), right("Right.dll"), copy("Left.dll");
    const meta::MethodSignatureReader from(caller.pe, caller.tables), to(derived.pe, derived.tables);
    const meta::MethodSignatureReader base(parent.pe, parent.tables), shared(left.pe, left.tables);
    const meta::MethodSignatureReader other(copy.pe, copy.tables), peer(right.pe, right.tables);
    const auto apply = base.read(0x06000001u);
    const auto select = base.read(0x06000003u);
    const auto local = to.read(0x06000002u);
    check(select.signature.children.at(1).type_token == local.signature.children.at(1).type_token &&
          left.bytes == copy.bytes, "expected colliding TypeRefs and identical generations");

    meta::AssemblyCatalog endpoints;
    const auto source = endpoints.add(caller.pe, caller.tables);
    const auto start = endpoints.add(derived.pe, derived.tables);
    const auto shared_slot = endpoints.add(left.pe, left.tables);
    const auto peer_slot = endpoints.add(right.pe, right.tables);
    const auto bind = [&](const meta::AssemblyCatalog& catalog, uint32_t token) {
        return meta::resolve_method_hierarchy(from, token, to, catalog);
    };
    expect_rejection(4, [&] { bind(endpoints, sites.instance); }, "accepted missing base module");
    auto indexes = endpoints;
    indexes.add(parent.pe, parent.tables);
    expect_rejection(4, [&] { bind(indexes, sites.instance); }, "read an index-only base");
    auto views = endpoints;
    const auto outside = views.add_view(parent.pe, parent.tables);
    auto stale = derived.bytes;
    stale.push_back(0); // Preserve the complete metadata, including the MVID.
    const meta::PeView changed_pe(stale);
    const meta::Tables changed_tables(changed_pe);
    const meta::MethodSignatureReader changed(changed_pe, changed_tables);
    expect_rejection(4, [&] {
        meta::resolve_method_hierarchy(from, sites.instance, changed, views);
    }, "accepted a different image for the same hierarchy endpoint");
    expect_rejection(4, [&] {
        meta::resolve_method_identity(from, sites.instance, to, views);
    }, "two-view lookup unexpectedly crossed an AssemblyRef");
    const auto inherited = [&](const meta::MethodBinding& result, uint32_t rid, uint32_t method) {
        check(result.referenced_module == start && result.declaring_module == outside &&
              result.referenced_type == (0x02000000u | rid) && result.declaring_type == result.referenced_type &&
              result.method_token == (0x06000000u | method) && result.target_mvid == apply.origin.mvid &&
              result.base_arguments.size() == 1 && result.base_arguments[0].empty() &&
              result.hierarchy.size() == 2 && result.hierarchy[0].module == start &&
              result.hierarchy[0].type_rid == rid && result.hierarchy[1].module == outside &&
              result.hierarchy[1].type_rid == rid, "wrong cross-module declaring identity");
    };
    inherited(bind(views, sites.instance), 2, 1);
    inherited(bind(views, sites.left), 4, 3);
    const auto nearest = bind(views, sites.right);
    check(nearest.referenced_module == start && nearest.declaring_module == start &&
          nearest.method_token == 0x06000002u && nearest.target_mvid == local.origin.mvid &&
          nearest.hierarchy.size() == 1 && nearest.base_arguments.empty(), "missed nearest module-local overload");
    expect_rejection(4, [&] { bind(views, sites.constructor); }, "cross-module constructor inheritance");
    expect_rejection(4, [&] { bind(views, sites.generic); }, "accepted a missing generic overload");
    auto ambiguous = views;
    ambiguous.add_view(parent.pe, parent.tables);
    expect_rejection(4, [&] { bind(ambiguous, sites.instance); }, "ambiguous base module accepted");

    NeighborScopes graph{views, {{source, &from}, {start, &to}, {outside, &base}, {shared_slot, &shared},
                                 {peer_slot, &peer}, {outside + 1, &other}}, outside, shared_slot, outside + 1, false};
    const meta::MethodHierarchyResolver resolver{&graph, source, start, NeighborScopes::read, NeighborScopes::resolve};
    auto incomplete = resolver;
    incomplete.reader = nullptr;
    expect_rejection(3, [&] {
        meta::resolve_method_hierarchy(sites.instance, incomplete);
    }, "accepted a hierarchy without a reader");
    incomplete = resolver;
    incomplete.resolve = nullptr;
    expect_rejection(3, [&] {
        meta::resolve_method_hierarchy(sites.instance, incomplete);
    }, "accepted a hierarchy without a type resolver");
    const auto lookup = [&] { return meta::resolve_method_hierarchy(sites.left, resolver); };
    inherited(lookup(), 4, 3);
    graph.isolated = true;
    expect_rejection(4, lookup, "mixed generations of a base signature");
    inherited(meta::resolve_method_hierarchy(sites.instance, resolver), 2, 1);
    graph.isolated = false;
    inherited(lookup(), 4, 3);

    // Use a new catalog for every mutation. Neither an identical MVID nor
    // another catalog's row number licenses reading the original bytes.
    const auto malformed = [&](const std::vector<uint8_t>& bytes, size_t at) {
        const meta::PeView pe(bytes);
        const meta::Tables tables(pe);
        auto altered = endpoints;
        altered.add_view(pe, tables);
        try {
            bind(altered, sites.instance);
        } catch (const meta::ParseError& error) {
            if (error.status != 3 || error.offset != at) throw;
            return;
        }
        throw std::runtime_error("invalid cross-module class hierarchy accepted");
    };
    const auto& tables = parent.tables;
    const auto edge = tables.offset(2, 2, 3);
    check(tables.offset(2, 2, 4) == edge + 2 && tables.get(2, 2, 3) == 5, "unexpected Extends layout");
    auto cycle = parent.bytes;
    cycle.at(apply.origin.signature.offset + 3) = 9; // Remove the exact overload before closing the loop.
    cycle.at(edge) = (4 << 2) | 1; // TypeRef to Wire.Service in Api.
    malformed(cycle, edge);
    const auto start_edge = derived.tables.offset(2, 2, 3);
    auto invalid = parent.bytes;
    invalid.at(tables.offset(2, 2, 0)) |= 0x20; // An interface is never a class base.
    malformed(invalid, start_edge);
    invalid = parent.bytes;
    invalid.at(tables.offset(2, 2, 0) + 1) |= 1; // Sealed.
    malformed(invalid, start_edge);
    inherited(bind(views, sites.instance), 2, 1);
}

void check_projected_arguments(const meta::MethodBinding& binding, bool choice, size_t api, size_t relay) {
    using Kind = meta::ElementType;
    const auto var = [](const meta::TypeNode& node, uint32_t index) {
        return node.kind == Kind::Var && node.variable == index;
    };
    const auto element = [](const meta::TypeNode& node) -> const meta::TypeNode& {
        check(node.kind == Kind::SzArray && node.children.size() == 1, "expected projected vector");
        return node.children[0];
    };
    check(binding.base_arguments.size() == 2, "missing raw base edge");
    const auto& first = binding.base_arguments[0];
    const auto& second = binding.base_arguments[1];
    const auto& args = binding.declaring_arguments;
    const auto right = choice ? 0u : 1u;
    check(first.size() == 2 && second.size() == (choice ? 5u : 4u) && args.size() == second.size() &&
          first[right].kind == Kind::Class && second[0].kind == Kind::Class &&
          first[right].type_token == second[0].type_token && var(second[1], right),
          "expected the same TypeRef number for Right in Api and Left in Relay");
    const auto item = first[right].type_token;
    const auto& origins = binding.declaring_origins;
    const auto named = [&](size_t i, uint32_t index, const meta::TypeNode& type, size_t scope) {
        const auto& name = origins.at(i);
        check(type.kind == Kind::Class && type.type_token == item && name.node_index == index &&
              name.type_token == item && name.module == scope, "incorrect projected name origin");
    };
    check(origins.size() == (choice ? 6u : 2u), "incorrect number of projected names");
    named(0, 0, args[0], relay);
    named(1, 1, args[1], api);
    if (choice) {
        check(element(second[2]).type_token == item && var(element(second[3]), 0),
              "unexpected raw array arguments");
        named(2, 3, element(args[2]), relay);
        named(3, 5, element(args[3]), api);
        check(first[1].kind == Kind::GenericInst && var(second[4], 1) &&
              args[4].kind == Kind::GenericInst && args[4].children.size() == 2 &&
              args[4].children[0].kind == Kind::Class && args[4].children[0].type_token == 0x02000004u &&
              origins[4].node_index == 7 && origins[4].type_token == 0x02000004u && origins[4].module == api,
              "generic head lost its defining module");
        named(5, 8, args[4].children[1], api);
    } else {
        check(var(first[0], 0) && var(second[2], 0) && var(element(second[3]), 0) &&
              var(args[2], 0) && var(element(args[3]), 0), "lost or captured a projected variable");
    }
}

void check_projections(const Module& caller, const NeighborSites& sites) {
    const Module api("projections/Api.dll"), relay("projections/Relay.dll"), outside("projections/Outside.dll");
    const Module left("Left.dll"), right("Right.dll"), copy("Left.dll");
    const meta::MethodSignatureReader from(caller.pe, caller.tables), to(api.pe, api.tables);
    const meta::MethodSignatureReader middle(relay.pe, relay.tables), base(outside.pe, outside.tables);
    const meta::MethodSignatureReader shared(left.pe, left.tables), other(copy.pe, copy.tables);
    const meta::MethodSignatureReader peer(right.pe, right.tables);
    const auto mvid = base.read(0x06000001u).origin.mvid;
    meta::AssemblyCatalog endpoints;
    const auto source = endpoints.add(caller.pe, caller.tables);
    const auto start = endpoints.add(api.pe, api.tables);
    const auto shared_slot = endpoints.add(left.pe, left.tables);
    const auto peer_slot = endpoints.add(right.pe, right.tables);
    const auto final_slot = endpoints.add_view(outside.pe, outside.tables);
    const auto bind = [&](const meta::AssemblyCatalog& catalog, uint32_t token) {
        return meta::resolve_method_hierarchy(from, token, to, catalog);
    };
    expect_rejection(4, [&] { bind(endpoints, sites.type_first); }, "missing intermediate generic module");
    auto indexes = endpoints;
    indexes.add(relay.pe, relay.tables);
    expect_rejection(4, [&] { bind(indexes, sites.type_first); }, "read an index-only generic module");
    auto views = endpoints;
    const auto via = views.add_view(relay.pe, relay.tables);
    expect_rejection(4, [&] {
        meta::resolve_method_identity(from, sites.type_first, to, views);
    }, "dual-view lookup crossed a constructed external base");
    const auto verify = [&](const meta::MethodBinding& result, uint32_t row) {
        const bool choice = row >= 5;
        const auto owner = choice ? 3u : 2u;
        const auto initial = choice ? 5u : 2u;
        const auto& path = result.hierarchy;
        check(result.referenced_module == start && result.declaring_module == final_slot &&
              result.referenced_type == (0x02000000u | initial) && result.declaring_type == (0x02000000u | owner) &&
              result.method_token == (0x06000000u | row) && result.target_mvid == mvid &&
              path.size() == 3 && path[0].module == start && path[0].type_rid == initial &&
              path[1].module == via && path[1].type_rid == owner &&
              path[2].module == final_slot && path[2].type_rid == owner, "wrong generic declaring module or type");
        check_projected_arguments(result, choice, start, via);
    };
    const auto projected = bind(views, sites.closed_int);
    verify(projected, 1);
    verify(bind(views, sites.closed_text), 1);
    verify(bind(views, sites.type_first), 2);
    verify(bind(views, sites.method_first), 3);
    verify(bind(views, sites.left), 5);
    verify(bind(views, sites.right), 6);
    verify(bind(views, sites.generic), 7);
    verify(bind(views, sites.left_array), 8);
    verify(bind(views, sites.right_array), 9);
    verify(bind(views, sites.right_holder), 10);
    expect_rejection(4, [&] { bind(views, sites.left_holder); }, "confused Holder<Left> and Holder<Right>");

    NeighborScopes graph{views, {{source, &from}, {start, &to}, {via, &middle}, {final_slot, &base},
                                 {shared_slot, &shared}, {peer_slot, &peer}, {via + 1, &other}},
                         via, shared_slot, via + 1, false};
    const meta::MethodHierarchyResolver resolver{&graph, source, start, NeighborScopes::read, NeighborScopes::resolve};
    const auto lookup = [&](uint32_t token) { return meta::resolve_method_hierarchy(token, resolver); };
    verify(lookup(sites.left_array), 8);
    graph.isolated = true;
    expect_rejection(4, [&] { lookup(sites.left); }, "accepted a projected type from a different generation");
    expect_rejection(4, [&] { lookup(sites.left_array); }, "mixed generations inside projected arrays");
    verify(lookup(sites.right_array), 9);
    verify(lookup(sites.right_holder), 10);
    graph.isolated = false;
    verify(lookup(sites.left_array), 8);

    // !1 belongs to Relay.Adapter<T, U>, even though the final owner has four
    // arguments. Reject !2 at the Relay blob, then recover on the original view.
    const auto index = projected.base_arguments[1][1].file_offset + 1;
    auto invalid = relay.bytes;
    check(invalid.at(index) == 1, "unexpected projected variable encoding");
    invalid.at(index) = 2;
    const meta::PeView damaged(invalid);
    const meta::Tables tables(damaged);
    endpoints.add_view(damaged, tables);
    try {
        bind(endpoints, sites.closed_int);
        throw std::runtime_error("accepted an unbound intermediate variable");
    } catch (const meta::ParseError& error) {
        check(error.status == 3 && error.offset == index, "wrong intermediate variable diagnostic");
    }
    verify(bind(views, sites.closed_int), 1);
}

void record(const Module& caller, const Module& target, const meta::AssemblyCatalog* catalog,
            uint32_t token, std::string_view site, bool controls) {
    const auto& from = caller.tables;
    const auto& to = target.tables;
    const auto member = token >> 24 == 43 ? meta::read_method_spec(caller.pe, from, token).method_token : token;
    check(member >> 24 == 10, "site must reference a MemberRef");
    std::cout << member << ' ';
    meta::MethodBinding binding{};
    try {
        binding = meta::resolve_method_identity(caller.pe, from, token, target.pe, to, catalog);
    } catch (const meta::ParseError& error) {
        if (error.status != 4 || !error.reason || !*error.reason) {
            throw;
        }
        std::cout << "missing\n";
        return;
    }
    check(binding.member_token == member, "incorrect MemberRef after unwrapping MethodSpec");
    if (controls && site == "LeftItem") {
        check_context(caller, target, token, binding);
    }
    if (controls && site == "Signed") {
        check_catalog(caller, target, token, binding);
        check_same_mvid(caller, token);
        check_views(caller, token, binding);
    }
    if (controls && site == "Instance") check_hierarchy(caller, token);
    std::cout << to.string(to.get(32, 1, 7)) << ' ' << mvid(binding.target_mvid) << ' '
              << binding.declaring_type << ' ' << binding.method_token << ' ';
    if (catalog) {
        std::cout << "forwarded\n";
        return;
    }
    if (token >> 24 != 43 && (from.get(10, member & rid_mask, 0) & 7) != 4) {
        std::cout << "- -\n";
        return;
    }
    try {
        const auto closed = meta::close_linked_method_spec(caller.pe, from, token, target.pe, to);
        check(closed.referenced_type == binding.referenced_type &&
              closed.method_token == binding.method_token && closed.target_mvid == binding.target_mvid &&
              closed.declaring_type == binding.declaring_type && closed.origin.token == token,
              "closure changed the bound declaration");
        std::cout << arguments(closed.declaring_arguments) << ' ' << arguments(closed.arguments) << '\n';
    } catch (const meta::ParseError& error) {
        if (error.status != 5 || !error.reason || !*error.reason) {
            throw;
        }
        std::cout << "constraint\n";
    }
}

// Only the small instruction vocabulary emitted by Sites.cs is accepted.
// The CLR log is never passed to the NovaCLR process.
void inspect(const Module& caller, const Module& target, const meta::AssemblyCatalog* catalog,
             const std::string& variant) {
    const auto& from = caller.tables;
    const meta::CatchTypeCounts counts{from.count(1), from.count(2), from.count(27)};
    NeighborSites neighbors;
    const auto last = from.count(2);
    check(from.string(from.get(2, last, 1)) == "InheritedSites" &&
          from.get(2, last, 5) + 3 == from.count(6), "expected four separate inheritance cases");
    for (uint32_t row = 1; row <= from.count(6); ++row) {
        const auto name = from.string(from.get(6, row, 3));
        const auto il = caller.pe.method_body(from.get(6, row, 0), from.offset(6, row, 0), counts).il;
        const meta::ByteReader code(caller.bytes, il);
        if (row >= from.get(2, last, 5)) {
            if (name == "Create") neighbors.constructor = code.read32(il.offset + 2);
            if (variant == "reordered") check_inherited_site(caller, target, name, code, il);
            continue;
        }
        size_t sites = 0;
        for (size_t offset = 0; offset < il.size; ++offset) {
            switch (code.read8(il.offset + offset)) {
            case 0x02: case 0x03: case 0x2a: case 0x4a: case 0x58:
                break; // ldarg.0/1, ret, ldind.i4, add
            case 0x28: case 0x6f: {
                const auto token = code.read32(il.offset + offset + 1);
                if (name == "Instance") neighbors.instance = token;
                if (name == "LeftItem") neighbors.left = token;
                if (name == "RightItem") neighbors.right = token;
                if (name == "GenericArray") neighbors.generic = token;
                if (name == "ClosedInt") neighbors.closed_int = token;
                if (name == "ClosedText") neighbors.closed_text = token;
                if (name == "TypeFirst") neighbors.type_first = token;
                if (name == "MethodFirst") neighbors.method_first = token;
                if (name == "LeftArray") neighbors.left_array = token;
                if (name == "RightArray") neighbors.right_array = token;
                if (name == "LeftHolder") neighbors.left_holder = token;
                if (name == "RightHolder") neighbors.right_holder = token;
                std::cout << name << ' ' << (0x06000000u | row) << ' ' << offset << ' ' << token << ' ';
                record(caller, target, catalog, token, name, variant == "normal");
                offset += 4;
                ++sites;
                break;
            }
            default: throw std::runtime_error("unexpected IL in " + std::string(name));
            }
        }
        check(sites == (name == "Repeated" ? 2u : 1u), "unexpected call count");
    }
    if (variant == "normal") {
        check_neighbors(caller, neighbors);
        check_projections(caller, neighbors);
    }
}

void run(const std::string& variant, const fs::path& runtime) {
    const Module caller("Caller.dll");
    const Module api(fs::path(variant) / "Api.dll");
    if (variant != "forwarded") {
        inspect(caller, api, nullptr, variant);
        return;
    }
    const Module moved("forwarded/Moved.dll"), left("Left.dll"), right("Right.dll");
    const Module facade(runtime / "System.Runtime.dll"), core(runtime / "System.Private.CoreLib.dll");
    const Module keys("first/Api.dll");
    check(keys.tables.count(35) == 2 && (keys.tables.get(35, 2, 4) & 1u), "expected full public key");
    check(meta::read_assembly_ref(keys.pe, keys.tables, 2) != meta::token_identity(core.pe, core.tables),
          "full public key control");
    check(meta::token_reference_identity(keys.pe, keys.tables, 2) == meta::token_identity(core.pe, core.tables),
          "full public key was not normalized");
    check(meta::token_reference_identity(keys.pe, keys.tables, 1) == meta::read_assembly_ref(keys.pe, keys.tables, 1),
          "token-only reference changed");
    expect_rejection(3, [&] { meta::token_reference_identity(keys.pe, core.tables, 2); }, "mixed key scope");
    meta::AssemblyCatalog catalog;
    for (const auto* module : {&caller, &api, &moved, &left, &right, &facade, &core}) {
        catalog.add(module->pe, module->tables);
    }
    inspect(caller, moved, &catalog, variant);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "expected variant and runtime directory");
        run(argv[1], argv[2]);
        check(std::cout.good(), "failed to write method identities");
        return 0;
    } catch (const meta::ParseError& error) {
        std::fprintf(stderr, "parse %d at file offset %zu: %s\n", error.status, error.offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
