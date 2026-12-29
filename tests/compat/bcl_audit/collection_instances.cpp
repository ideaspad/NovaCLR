#include "metadata/linked_generic.h"
#include "vm/typed/linked_scalar.h"
#include "vm/loading/load_context.h"

#include <array>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr::metadata;

void check(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

template<class F>
void rejects(int status, F action) {
    try {
        action();
    } catch (const ParseError& e) {
        if (e.status != status) throw;
        return;
    }
    throw std::runtime_error("invalid binding accepted");
}

std::string hex(const std::array<uint8_t, 16>& value) {
    std::string result;
    constexpr char digits[] = "0123456789ABCDEF";
    for (auto b : value) {
        result.push_back(digits[b >> 4]);
        result.push_back(digits[b & 15]);
    }
    return result;
}

size_t load(AssemblyCatalog& catalog, const char* file) {
    std::ifstream stream(file, std::ios::binary);
    check(stream.good(), "missing fixture");
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    const PeView pe(bytes);
    return catalog.add_view(pe, Tables(pe));
}

using E = ElementType;
struct Site {
    const char* name;
    std::vector<E> types;
    std::vector<E> methods;
};

void compare(const std::vector<TypeNode>& actual, const std::vector<E>& expected) {
    check(actual.size() == expected.size(), "wrong generic arity");
    for (size_t i = 0; i < actual.size(); ++i)
        check(actual[i].kind == expected[i] && !actual[i].type_token && actual[i].children.empty(),
              "wrong generic argument");
}

std::vector<std::string> leaves(const std::vector<std::vector<uint8_t>>& images) {
    std::set<std::string> references;
    for (const auto& bytes : images) {
        const PeView pe(bytes);
        const Tables tables(pe);
        for (uint32_t rid = 1; rid <= tables.count(35); ++rid)
            references.insert(read_assembly_ref(pe, tables, rid));
    }
    for (const auto& bytes : images) {
        const PeView pe(bytes);
        references.erase(token_identity(pe, Tables(pe)));
    }
    return {references.begin(), references.end()};
}

// The same array field may occur at several IL offsets in one method.
// Verifying one length read is independent of authorizing a whole body.
void list_loads(const std::vector<uint8_t>& bytes, uint32_t ensure) {
    namespace typed = novaclr::vm::typed;
    using F = typed::LinkedField;
    const auto image = parse_image(bytes.data(), bytes.size());
    const typed::Module module(image);
    const auto& method = image.methods.at((ensure & 0xffffffu) - 1);
    check(method.name == "EnsureCapacity" && method.token == ensure, "wrong EnsureCapacity declaration");
    for (const auto offset : {0x0eu, 0x20u}) {
        check(typed::linked_list_load(module, method, offset, F::ListItems), "missing array length read");
        check(!typed::linked_list_load(module, method, offset, F::ListSize), "false size field");
    }
    for (const auto offset : {0u, 8u, 0x0fu, 0x13u, 0x1au, 0x25u, UINT32_MAX})
        check(!typed::linked_list_load(module, method, offset, F::ListItems), "wrong field location");
    const auto& add = image.methods.at(0xa450 - 1);
    check(add.name == "Add" && !typed::linked_list_load(module, add, 9, F::ListItems),
          "array stored in a local accepted as an immediate length read");
    const auto& growth = image.methods.at(0xa463 - 1);
    check(growth.name == "GetNewCapacity" && typed::linked_list_load(module, growth, 1, F::ListItems) &&
          typed::linked_list_load(module, growth, 11, F::ListItems), "nested length reads");
    check(!typed::linked_list_reader(module, method) && !typed::linked_list_reader(module, growth),
          "partial verification admitted an entire body");
}

}  // namespace

int main(int argc, char** argv) try {
    using namespace novaclr::metadata;
    check(argc == 6, "require oracle, caller, CoreLib, Collections and Runtime");
    std::ifstream oracle(argv[1]);
    std::string source_id, target_id;
    check(static_cast<bool>(oracle >> source_id >> target_id), "missing identities");
    AssemblyCatalog catalog;
    const auto source = load(catalog, argv[2]);
    const auto core = load(catalog, argv[3]);
    const auto& from = catalog.open(source);
    const auto& target = catalog.open(core);
    const auto bind = [&](uint32_t token, const AssemblyView& input) {
        return close_instance_hierarchy(input.pe, input.tables, token, target.pe, target.tables, {}, {}, catalog);
    };
    const Site sites[]{
        {"Narrow", {E::I4}, {}}, {"Wide", {E::I8}, {}}, {"Pair", {E::I4, E::I8}, {}},
        {"Count", {E::U4}, {}}, {"ConvertItems", {E::I4}, {E::I8}}, {"Ensure", {E::I4}, {}}
    };
    uint32_t narrow = 0;
    size_t collections = 0;
    novaclr::vm::loading::LoadContext context;
    std::vector<std::vector<uint8_t>> images{from.pe.bytes()};
    rejects(4, [&] { context.load(images, {}); });
    const auto missing = context.load(images, leaves(images));
    std::optional<novaclr::vm::loading::AssemblyHandle> caller;
    for (const auto& test : sites) {
        std::string name;
        uint32_t token, owner, method;
        check(static_cast<bool>(oracle >> name >> token >> owner >> method) && name == test.name, "site drift");
        if (!narrow) {
            narrow = token;
            rejects(4, [&] { bind(token, from); }); // Missing forwarding facade.
            rejects(5, [&] { context.describe_instance(missing, token); }); // Platform leaf has no image.
            check(context.unload() == 0, "missing context unload");
            collections = load(catalog, argv[4]);
            images.push_back(target.pe.bytes());
            images.push_back(catalog.open(collections).pe.bytes());
            images.push_back(catalog.open(load(catalog, argv[5])).pe.bytes());
            caller = context.load(images, leaves(images));
            rejects(2, [&] { context.describe_instance(missing, token); });
        }
        rejects(5, [&] {
            close_method_hierarchy(from.pe, from.tables, token, target.pe, target.tables, {}, {}, catalog);
        });
        const auto actual = bind(token, from);
        check(actual.origin.token == token && hex(actual.origin.mvid) == source_id &&
              actual.method_token == method && hex(actual.target_mvid) == target_id &&
              actual.target_assembly == read_assembly_identity(target.pe, target.tables) &&
              actual.referenced_type == owner && actual.declaring_type == owner &&
              actual.referenced_module == core && actual.declaring_module == core &&
              actual.hierarchy.size() == 1 && actual.hierarchy.front().module == core &&
              actual.hierarchy.front().type_rid == (owner & 0x00ffffffu), "wrong declaration identity");
        compare(actual.declaring_arguments, test.types);
        compare(actual.arguments, test.methods);
        const auto bound = context.describe_instance(*caller, token);
        const auto& closed = bound.instantiation.value();
        check(bound.token == method && bound.type.mvid == actual.target_mvid &&
              bound.type.type_rid == (owner & 0x00ffffffu) &&
              context.describe(closed.declaring_type).mvid == bound.type.mvid &&
              closed.named_types.empty(), "wrong load context instantiation");
        compare(closed.declaring_arguments, test.types);
        compare(closed.arguments, test.methods);
        if (name == "Ensure") list_loads(target.pe.bytes(), bound.token);
        if ((token >> 24) == 10) {
            const auto open = context.describe_member(*caller, token);
            check(!open.instantiation && open.token == bound.token, "open MemberRef regression");
        } else {
            rejects(5, [&] { context.describe_member(*caller, token); });
        }
        std::cout << name << " " << std::hex << token << " " << method << std::dec << "\n";
    }
    std::string extra;
    check(!(oracle >> extra), "unexpected site");
    const auto sig = from.tables.blob(from.tables.get(10, narrow & 0x00ffffffu, 2));
    check(sig.size == 5 && from.pe.bytes().at(sig.offset + 2) == 1, "unexpected Add signature");
    AssemblyCatalog other;
    const auto& destination = other.open(load(other, argv[3]));
    load(other, argv[4]);
    load(other, argv[5]);
    const auto mutation = [&](size_t slot, uint8_t byte, int status) {
        auto changed = from.pe.bytes();
        changed.at(sig.offset + slot) = byte;
        const PeView wrong(changed);
        const Tables tables(wrong);
        auto graph = other;
        const auto& altered = graph.open(graph.add_view(wrong, tables));
        rejects(status, [&] {
            close_instance_hierarchy(altered.pe, altered.tables, narrow, destination.pe, destination.tables,
                                     {}, {}, graph);
        });
    };
    mutation(2, 8, 4);    // Same owner and name, wrong return type.
    mutation(0, 0, 5);    // Static member, no HASTHIS.
    mutation(0, 0x60, 3); // EXPLICITTHIS is not an instance MemberRef.
    rejects(4, [&] {
        const auto& facade = catalog.open(collections);
        close_instance_hierarchy(from.pe, from.tables, narrow, facade.pe, facade.tables, {}, {}, catalog);
    });
    check(bind(narrow, from).method_token == 0x0600a450, "failed recovery");
    const auto previous = context.describe_instance(*caller, narrow).instantiation->declaring_type;
    check(context.unload() == 0, "unload");
    const auto loaded = context.load(images, leaves(images));
    rejects(2, [&] { context.describe_instance(*caller, narrow); });
    rejects(2, [&] { context.describe(previous); });
    check(context.describe_instance(loaded, narrow).token == 0x0600a450, "failed reload");
    check(context.unload() == 0, "final unload");
    std::cout << "PASS 6 instance declarations, static rejection, forwarding, signature and recovery\n";
    return 0;
} catch (const novaclr::metadata::ParseError& e) {
    std::cerr << e.status << " at " << e.offset << " " << e.reason << "\n";
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
