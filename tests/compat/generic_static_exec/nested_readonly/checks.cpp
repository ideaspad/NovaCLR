#include "metadata/image.h"
#include "vm/managed_calls.h"
#include "vm/typed/module_index.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm;

metadata::Image load_image(const char* file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) throw std::runtime_error(std::string("cannot open ") + file);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    return metadata::parse_image(bytes.data(), bytes.size());
}

const metadata::Method& find_method(const metadata::Image& image, const char* name) {
    const metadata::Method* result = nullptr;
    if (metadata::resolve_method(image, "Guest", name, "i32(i32)", result))
        throw std::runtime_error(std::string("missing Guest.") + name);
    return *result;
}

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template<class Action>
ir::Error expect_error(Action action, int status, std::string_view reason = {}) {
    try {
        action();
    } catch (const ir::Error& error) {
        if (error.status == status && (reason.empty() || error.reason == reason)) return error;
        throw std::runtime_error("unexpected ir::Error status=" + std::to_string(error.status) +
                                 " reason=" + std::string(error.reason ? error.reason : ""));
    }
    throw std::runtime_error("expected ir::Error status=" + std::to_string(status));
}

uint32_t find_typedef(const typed::Module& module, std::string_view name) {
    const auto& t = module.tables;
    for (uint32_t rid = 1; rid <= t.count(2); ++rid) {
        if (t.string(t.get(2, rid, 1)) == name) return rid;
    }
    throw std::runtime_error("missing TypeDef " + std::string(name));
}

uint32_t find_fielddef(const typed::Module& module, uint32_t type_rid, std::string_view name) {
    const auto& t = module.tables;
    const auto begin = t.get(2, type_rid, 4);
    const auto end = type_rid == t.count(2) ? t.count(4) + 1 : t.get(2, type_rid + 1, 4);
    for (uint32_t row = begin; row < end; ++row) {
        if (t.string(t.get(4, row, 1)) == name) return row;
    }
    throw std::runtime_error("missing FieldDef " + std::string(name));
}

void write_u32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    bytes.at(offset) = static_cast<uint8_t>(value & 0xffu);
    bytes.at(offset + 1) = static_cast<uint8_t>((value >> 8) & 0xffu);
    bytes.at(offset + 2) = static_cast<uint8_t>((value >> 16) & 0xffu);
    bytes.at(offset + 3) = static_cast<uint8_t>((value >> 24) & 0xffu);
}

void write_u16(std::vector<uint8_t>& bytes, size_t offset, uint16_t value) {
    bytes.at(offset) = static_cast<uint8_t>(value & 0xffu);
    bytes.at(offset + 1) = static_cast<uint8_t>((value >> 8) & 0xffu);
}

std::map<const metadata::Image*, typed::StaticState*>* active_states = nullptr;

typed::StaticState* resolve_active_state(const metadata::Image& peer) {
    return active_states ? active_states->at(&peer) : nullptr;
}

int32_t run_method(typed::ModuleIndex& index, const std::vector<const metadata::Image*>& loaded,
                   const metadata::Image& client, const char* name, int32_t arg,
                   std::map<const metadata::Image*, typed::StaticState*>& states,
                   uint64_t budget = 100000, uint32_t depth = 32) {
    const auto plan = index.compile(client, find_method(client, name), loaded);
    typed::StaticImages images{plan.dependencies.get(), {}};
    for (const auto& item : plan.closed_owners) {
        if (!item.second.defining_image) continue;
        images.states.emplace(item.second.defining_image, states.at(item.second.defining_image));
    }
    struct Guard {
        std::map<const metadata::Image*, typed::StaticState*>* previous;
        ~Guard() { active_states = previous; }
    } guard{active_states};
    active_states = &states;
    return typed::execute_with_images(plan, &arg, 1, budget, depth, *states.at(&client), images,
                                      &resolve_active_state);
}

void check_missing_bases(const metadata::Image& root, const metadata::Image& middle,
                         const metadata::Image& leaf, const metadata::Image& client,
                         const metadata::Image& moved_root, const metadata::Image& moved_leaf) {
    // 1. Missing Middle.dll while Root + Leaf + Client are loaded.
    {
        typed::ModuleIndex index;
        typed::StaticState s_root, s_leaf, s_client;
        std::map<const metadata::Image*, typed::StaticState*> states{
            {&root, &s_root}, {&leaf, &s_leaf}, {&client, &s_client},
        };
        const auto err = expect_error([&] {
            (void)run_method(index, {&root, &leaf, &client}, client, "Cold", 11, states);
        }, 5, "unavailable imported static owner");
        require(err.image == &leaf, "missing Middle base must blame Leaf");
        require(s_leaf.initializers.empty() && s_root.integers.empty(), "missing base ran code");
    }
    // 2. Missing Middle.dll in moved build must fail with status 5 (not MissingFieldException).
    {
        typed::ModuleIndex index;
        expect_error([&] {
            (void)index.compile(client, find_method(client, "Shared"), {&moved_root, &moved_leaf, &client});
        }, 5, "unavailable imported static owner");
    }
    // 3. Missing Root.dll while Middle + Leaf + Client are loaded.
    {
        typed::ModuleIndex index;
        typed::StaticState s_mid, s_leaf, s_client;
        std::map<const metadata::Image*, typed::StaticState*> states{
            {&middle, &s_mid}, {&leaf, &s_leaf}, {&client, &s_client},
        };
        const auto err = expect_error([&] {
            (void)run_method(index, {&middle, &leaf, &client}, client, "Cold", 11, states);
        }, 5, "unavailable imported static owner");
        require(err.image == &middle, "missing Root base must blame Middle");
    }
}

void check_visibility_and_tampering(const metadata::Image& root, const metadata::Image& middle,
                                    const metadata::Image& leaf, const metadata::Image& client) {
    const typed::Module leaf_mod(leaf);
    const typed::Module middle_mod(middle);
    const typed::Module client_mod(client);

    // 1. Non-public enclosing class (Box -> NotPublic).
    {
        auto bytes = leaf.bytes;
        const auto box_rid = find_typedef(leaf_mod, "Box");
        const auto flags = leaf_mod.tables.get(2, box_rid, 0);
        write_u32(bytes, leaf_mod.tables.offset(2, box_rid, 0), (flags & ~7u));
        const auto tampered = metadata::parse_image(bytes.data(), bytes.size());
        typed::ModuleIndex index;
        expect_error([&] {
            (void)index.compile(client, find_method(client, "Cold"), {&root, &middle, &tampered, &client});
        }, 5, "unavailable imported static owner");
    }
    // 2. Non-public nested class (Cold -> NestedAssembly=5).
    {
        auto bytes = leaf.bytes;
        const auto cold_rid = find_typedef(leaf_mod, "Cold");
        const auto flags = leaf_mod.tables.get(2, cold_rid, 0);
        write_u32(bytes, leaf_mod.tables.offset(2, cold_rid, 0), (flags & ~7u) | 5u);
        const auto tampered = metadata::parse_image(bytes.data(), bytes.size());
        typed::ModuleIndex index;
        expect_error([&] {
            (void)index.compile(client, find_method(client, "Cold"), {&root, &middle, &tampered, &client});
        }, 5, "unavailable imported static owner");
    }
    // 3. Non-public nested base class in Middle (Step -> NestedAssembly=5).
    {
        auto bytes = middle.bytes;
        const auto step_rid = find_typedef(middle_mod, "Step");
        const auto flags = middle_mod.tables.get(2, step_rid, 0);
        write_u32(bytes, middle_mod.tables.offset(2, step_rid, 0), (flags & ~7u) | 5u);
        const auto tampered = metadata::parse_image(bytes.data(), bytes.size());
        typed::ModuleIndex index;
        typed::StaticState s_root, s_mid, s_leaf, s_client;
        std::map<const metadata::Image*, typed::StaticState*> states{
            {&root, &s_root}, {&tampered, &s_mid}, {&leaf, &s_leaf}, {&client, &s_client},
        };
        expect_error([&] {
            (void)run_method(index, {&root, &tampered, &leaf, &client}, client, "Cold", 11, states);
        }, 5, "unavailable imported static owner");
    }
    // 4. Sealed ancestor class (Step -> Sealed 0x100).
    {
        auto bytes = middle.bytes;
        const auto step_rid = find_typedef(middle_mod, "Step");
        const auto flags = middle_mod.tables.get(2, step_rid, 0);
        write_u32(bytes, middle_mod.tables.offset(2, step_rid, 0), flags | 0x100u);
        const auto tampered = metadata::parse_image(bytes.data(), bytes.size());
        typed::ModuleIndex index;
        expect_error([&] {
            (void)index.compile(client, find_method(client, "Cold"), {&root, &tampered, &leaf, &client});
        }, 5, "unsupported imported static owner");
    }
    // 5. Private static field must reject as inaccessible (status 3), never MissingFieldException.
    {
        auto bytes = leaf.bytes;
        const auto cold_rid = find_typedef(leaf_mod, "Cold");
        const auto value_row = find_fielddef(leaf_mod, cold_rid, "Value");
        const auto flags = leaf_mod.tables.get(4, value_row, 0);
        write_u16(bytes, leaf_mod.tables.offset(4, value_row, 0), static_cast<uint16_t>((flags & ~7u) | 1u));
        const auto tampered = metadata::parse_image(bytes.data(), bytes.size());
        typed::ModuleIndex index;
        expect_error([&] {
            (void)index.compile(client, find_method(client, "Cold"), {&root, &middle, &tampered, &client});
        }, 3, "inaccessible imported static field");
    }
    // 6. Instance field referenced via ldsfld must reject as unsupported storage (status 5), never MissingFieldException.
    {
        auto bytes = leaf.bytes;
        const auto cold_rid = find_typedef(leaf_mod, "Cold");
        const auto value_row = find_fielddef(leaf_mod, cold_rid, "Value");
        const auto flags = leaf_mod.tables.get(4, value_row, 0);
        write_u16(bytes, leaf_mod.tables.offset(4, value_row, 0), static_cast<uint16_t>(flags & ~0x10u));
        const auto tampered = metadata::parse_image(bytes.data(), bytes.size());
        typed::ModuleIndex index;
        expect_error([&] {
            (void)index.compile(client, find_method(client, "Cold"), {&root, &middle, &tampered, &client});
        }, 5, "unsupported imported static storage");
    }
    // 7. Cyclic nested TypeRef ResolutionScope must reject with status 3.
    {
        auto bytes = client.bytes;
        const auto& t = client_mod.tables;
        uint32_t cold_ref = 0;
        for (uint32_t rid = 1; rid <= t.count(1); ++rid) {
            if (t.string(t.get(1, rid, 1)) == "Cold" && (t.get(1, rid, 0) & 3u) == 3u) {
                cold_ref = rid;
                break;
            }
        }
        require(cold_ref != 0, "missing nested TypeRef Cold");
        write_u16(bytes, t.offset(1, cold_ref, 0), static_cast<uint16_t>((cold_ref << 2) | 3u));
        const auto tampered = metadata::parse_image(bytes.data(), bytes.size());
        typed::ModuleIndex index;
        expect_error([&] {
            (void)index.compile(tampered, find_method(tampered, "Cold"), {&root, &middle, &leaf, &tampered});
        }, 3, "cyclic nested TypeRef");
    }
    // 8. Version mismatch in Leaf's Middle AssemblyRef must reject with status 4.
    {
        auto bytes = leaf.bytes;
        const auto& t = leaf_mod.tables;
        unsigned found = 0;
        for (uint32_t rid = 1; rid <= t.count(35); ++rid) {
            if (t.string(t.get(35, rid, 6)) != "Middle") continue;
            ++bytes.at(t.offset(35, rid, 0));
            ++found;
        }
        require(found == 1, "missing Middle AssemblyRef in Leaf");
        const auto tampered = metadata::parse_image(bytes.data(), bytes.size());
        typed::ModuleIndex index;
        expect_error([&] {
            (void)index.compile(client, find_method(client, "Cold"), {&root, &middle, &tampered, &client});
        }, 4);
    }
    // 9. Tampered stsfld targeting an imported readonly field must reject with status 3.
    {
        const auto& set_div = find_method(client, "SetDivisor");
        const auto& cold = find_method(client, "Cold");
        require(client.bytes.at(set_div.il_offset + 1) == 0x80 && client.bytes.at(cold.il_offset) == 0x7e,
                "unexpected SetDivisor/Cold IL");
        auto bytes = client.bytes;
        for (size_t i = 1; i <= 4; ++i) bytes.at(set_div.il_offset + 1 + i) = client.bytes.at(cold.il_offset + i);
        const auto tampered = metadata::parse_image(bytes.data(), bytes.size());
        typed::ModuleIndex index;
        expect_error([&] {
            (void)index.compile(tampered, find_method(tampered, "SetDivisor"), {&root, &middle, &leaf, &tampered});
        }, 3, "store to readonly field");
    }
}

void check_negative_hierarchies(const metadata::Image& cycle_a, const metadata::Image& cycle_b,
                                const metadata::Image& cycle_client, const metadata::Image& bad_base,
                                const metadata::Image& bad_client) {
    // 1. Cross-assembly inheritance cycle (CycleA : CycleB, CycleB : CycleA).
    {
        typed::ModuleIndex index;
        expect_error([&] {
            (void)index.compile(cycle_client, find_method(cycle_client, "Read"),
                                {&cycle_a, &cycle_b, &cycle_client});
        }, 3, "circular imported static base");
    }
    // 2. Non-Object framework base class (BadDerived : System.Exception).
    {
        typed::ModuleIndex index;
        expect_error([&] {
            (void)index.compile(bad_client, find_method(bad_client, "Read"), {&bad_base, &bad_client});
        }, 5, "unsupported imported static owner");
    }
}

void check_verifier_and_limits(const metadata::Image& root, const metadata::Image& middle,
                               const metadata::Image& leaf, const metadata::Image& client) {
    typed::ModuleIndex index;
    const typed::Module client_mod(client);
    const std::vector<const metadata::Image*> all{&root, &middle, &leaf, &client};

    // 1. Verifier catches tampered BeforeFieldInit and initializer tokens on ClosedOwner.
    {
        auto lazy_plan = index.compile(client, find_method(client, "LazyRead"), all);
        require(lazy_plan.closed_owners.size() == 1 && lazy_plan.closed_owners.begin()->second.before_field_init,
                "expected BeforeFieldInit on Box.Lazy");
        lazy_plan.closed_owners.begin()->second.before_field_init = false;
        expect_error([&] {
            typed::verify(client_mod, lazy_plan, lazy_plan.methods.at(lazy_plan.entry));
        }, 3, "closed static owner disagrees with source IL");

        auto cold_plan = index.compile(client, find_method(client, "Cold"), all);
        require(cold_plan.closed_owners.size() == 1 && !cold_plan.closed_owners.begin()->second.before_field_init &&
                cold_plan.closed_owners.begin()->second.initializer != 0,
                "expected non-BeforeFieldInit initializer on Box.Cold");
        auto bad_bfi = cold_plan;
        bad_bfi.closed_owners.begin()->second.before_field_init = true;
        expect_error([&] {
            typed::verify(client_mod, bad_bfi, bad_bfi.methods.at(bad_bfi.entry));
        }, 3, "closed static owner disagrees with source IL");
        auto bad_init = cold_plan;
        bad_init.closed_owners.begin()->second.initializer = 0;
        expect_error([&] {
            typed::verify(client_mod, bad_init, bad_init.methods.at(bad_init.entry));
        }, 3, "closed static owner disagrees with source IL");
    }

    // 2. Budget/depth limits must NOT poison nested/derived cross-assembly static initializers.
    {
        typed::StaticState s_root, s_mid, s_leaf, s_client;
        std::map<const metadata::Image*, typed::StaticState*> states{
            {&root, &s_root}, {&middle, &s_mid}, {&leaf, &s_leaf}, {&client, &s_client},
        };
        expect_error([&] {
            (void)run_method(index, all, client, "Total", 15, states, 100000, 1);
        }, 7, "call depth limit");
        expect_error([&] {
            (void)run_method(index, all, client, "Total", 15, states, 2, 32);
        }, 7, "typed instruction budget");
        require(s_root.initializers.empty() && s_mid.initializers.empty() && s_leaf.initializers.empty(),
                "limit poisoned imported initializers");
        require(s_root.failures.empty() && s_mid.failures.empty() && s_leaf.failures.empty(),
                "limit poisoned imported failures");
        const auto value = run_method(index, all, client, "Total", 15, states, 100000, 32);
        require(value == 146, "recovery after limit returned wrong value");
        require(s_root.initializers.size() == 1 && s_mid.initializers.size() == 1 && s_leaf.initializers.size() == 1,
                "unexpected initializer count after recovery");
        require(s_root.initializers.begin()->second == typed::StaticState::Phase::Complete &&
                s_mid.initializers.begin()->second == typed::StaticState::Phase::Complete &&
                s_leaf.initializers.begin()->second == typed::StaticState::Phase::Complete,
                "expected Complete initializer phase across all 3 defining assemblies");
    }

    // 3. Failure caching, cross-image diagnostic attribution, and non-retry after repair.
    {
        typed::StaticState s_root, s_mid, s_leaf, s_client;
        std::map<const metadata::Image*, typed::StaticState*> states{
            {&root, &s_root}, {&middle, &s_mid}, {&leaf, &s_leaf}, {&client, &s_client},
        };
        const auto first = expect_error([&] {
            (void)run_method(index, all, client, "FailEnd", 22, states);
        }, 6, "System.TypeInitializationException");
        require(first.image == &root, "FailEnd fault must attribute to Root.dll");
        require(s_root.initializers.size() == 1 && s_mid.initializers.size() == 1 && s_leaf.initializers.size() == 1,
                "expected Failed state in all 3 assemblies");
        require(s_root.initializers.begin()->second == typed::StaticState::Phase::Failed &&
                s_mid.initializers.begin()->second == typed::StaticState::Phase::Failed &&
                s_leaf.initializers.begin()->second == typed::StaticState::Phase::Failed,
                "expected Failed phase across chain");
        require(s_root.failures.size() == 1 && s_mid.failures.size() == 1 && s_leaf.failures.size() == 1,
                "expected cached failure record in each defining image");
        // Repair divisor: retry would succeed if cctor ran again.
        require(run_method(index, all, client, "SetDivisor", 3, states) == 3, "SetDivisor failed");
        const auto second = expect_error([&] {
            (void)run_method(index, all, client, "FailEndSibling", 24, states);
        }, 6, "System.TypeInitializationException");
        require(second.image == &root, "cached sibling fault must preserve Root.dll attribution");
        require(run_method(index, all, client, "FaultCounts", 0, states) == 1110,
                "cached failure retried one or more cctors");
        require(s_client.initializers.empty() && s_client.failures.empty(),
                "defining-image failure leaked into client StaticState");
    }
}

}  // namespace

int main(int argc, char** argv) try {
    if (argc != 13) {
        std::cerr << "usage: checks Root Middle Leaf Client movedRoot movedMiddle movedLeaf "
                     "CycleA CycleB CycleClient BadBase BadClient\n";
        return 2;
    }
    const auto root = load_image(argv[1]);
    const auto middle = load_image(argv[2]);
    const auto leaf = load_image(argv[3]);
    const auto client = load_image(argv[4]);
    const auto moved_root = load_image(argv[5]);
    (void)load_image(argv[6]);
    const auto moved_leaf = load_image(argv[7]);
    const auto cycle_a = load_image(argv[8]);
    const auto cycle_b = load_image(argv[9]);
    const auto cycle_client = load_image(argv[10]);
    const auto bad_base = load_image(argv[11]);
    const auto bad_client = load_image(argv[12]);

    check_missing_bases(root, middle, leaf, client, moved_root, moved_leaf);
    check_visibility_and_tampering(root, middle, leaf, client);
    check_negative_hierarchies(cycle_a, cycle_b, cycle_client, bad_base, bad_client);
    check_verifier_and_limits(root, middle, leaf, client);
    std::cout << "NestedReadonlyChecks missing_bases=3 tamper=9 hierarchy=2 verifier=3 limits=2 cached=2\n";
    return 0;
} catch (const novaclr::ir::Error& error) {
    std::cerr << "status=" << error.status << " IL=" << error.il_offset << " " << error.reason << '\n';
    return 1;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << "metadata=" << error.status << " " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
