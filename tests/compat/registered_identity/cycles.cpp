#include "host/invoke.h"
#include "metadata/assembly_refs.h"
#include "novaclr.h"
#include "vm/loading/load_context.h"
#include "vm/typed/linked_method_spec.h"
#include "vm/typed/plan.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace {

using novaclr::host::cached_program;
using Row = std::array<int32_t, 5>;
enum Member { run, relay, leaf, bounce, advance, members };
constexpr const char* names[] = {"Run", "Relay", "Leaf", "Bounce", "Advance"};
constexpr const char* sides[] = {"Left", "Right", "Owner", "Head", "Middle"};
constexpr const char* closed_names[] = {"Direct", "Inherited", "Return"};
using Closed = std::array<int32_t, 3>;
constexpr const char* groups[] = {"forward", "alternate"};
constexpr const char* wrappers[] = {"ByDef", "ByRef", "BaseDef", "BaseRef"};
using Forwarded = std::array<std::array<int32_t, 4>, 2>;
constexpr Row inputs{0, 1, -1, INT32_MIN, INT32_MAX};
constexpr Row depths{0, 1, 2, 7, 63};
constexpr Row changes{3, 0, 5, -2, 0};
constexpr int32_t sentinel = 0x31415926;
using Observations = std::array<Row, members>;
using Pair = std::array<Observations, 2>;

std::string diagnostic() {
    char text[1024]{};
    uint32_t needed = 0;
    if (novaclr_diagnostic(text, sizeof text, &needed) != 0) return "<unavailable>";
    return text;
}

[[noreturn]] void fail(const char* expr, int line) {
    std::fprintf(stderr, "cycle check %d failed (%s), last ABI diagnostic: %s\n",
                 line, expr, diagnostic().c_str());
    std::exit(1);
}

#define CHECK(expr) do { if (!(expr)) fail(#expr, __LINE__); } while (false)

std::array<Pair, 2> read_rows(const char* path, Closed& closed, Forwarded& forwarded) {
    std::ifstream file(path);
    for (size_t i = 0; i < closed.size(); ++i) {
        std::string label, method, owner;
        CHECK(file >> label >> method >> owner >> closed[i]);
        CHECK(label == "closed" && method == closed_names[i]);
        CHECK(owner == (i == 0 ? "Ring.Right" : "Ring.Owner"));
    }
    for (size_t g = 0; g < forwarded.size(); ++g) {
        for (size_t i = 0; i < forwarded[g].size(); ++i) {
            std::string label, method, owner;
            CHECK(file >> label >> method >> owner >> forwarded[g][i]);
            CHECK(label == groups[g] && method == wrappers[i]);
            CHECK(owner == (i < 2 ? "Ring.Right" : "Ring.Owner"));
        }
    }
    std::array<Pair, 2> rows{};
    for (int g = 0; g < 2; ++g) {
        for (int side = 0; side < 2; ++side) {
            for (int m = 0; m < members; ++m) {
                std::string name, method;
                int generation = -1;
                CHECK(file >> generation >> name >> method);
                CHECK(generation == g && name == sides[side] && method == names[m]);
                for (auto& item : rows[g][side][m]) CHECK(file >> item);
            }
        }
    }
    CHECK((file >> std::ws).eof());
    return rows;
}

struct Image {
    uint64_t context;
    int side;
    uint64_t assembly = 0;
    std::array<uint64_t, members> methods{};

    uint64_t resolve(int member) const {
        uint64_t handle = 0;
        const auto type = std::string("Ring.") + sides[side];
        CHECK(novaclr_resolve(context, assembly, type.c_str(), names[member], "i32(i32)", &handle) == 0);
        CHECK(handle);
        return handle;
    }

    void invalidated() const {
        for (int i = 0; i < members; ++i) {
            CHECK(!cached_program(methods[i]));
            CHECK(resolve(i) == methods[i]);
        }
    }

    int32_t call(int member, int32_t x) const {
        int32_t value = sentinel;
        CHECK(novaclr_invoke_i32(context, methods[member], &x, 1, &value) == 0);
        return value;
    }

    void verify(int member, const Row& expected, size_t functions) const {
        const auto& args = member == bounce ? depths : inputs;
        Row result{};
        const uint64_t method = methods[member];
        CHECK(novaclr_invoke_i32_batch(context, method, args.data(), 1, 5, result.data()) == 0);
        CHECK(result == expected);
        const auto* cached = cached_program(method);
        CHECK(cached && cached->functions.size() == functions);
        CHECK(call(member, args.back()) == expected.back() && cached_program(method) == cached);
    }

    void reject(int member, const char* reason, const Image& origin, int location) const {
        const uint64_t method = methods[member];
        const auto& args = member == bounce ? depths : inputs;
        char text[256]{};
        std::snprintf(text, sizeof text, "0x%08X IL_%04X: %s [Cycle%s.dll!Ring.%s.%s]",
                      0x06000001u + location, location == bounce ? 10u : 1u, reason,
                      sides[origin.side], sides[origin.side], names[location]);
        int32_t value = sentinel;
        CHECK(novaclr_invoke_i32(context, method, args.data(), 1, &value) == 5);
        CHECK(value == sentinel && diagnostic() == std::string("invoke: ") + text);
        Row result{};
        result.fill(sentinel);
        CHECK(novaclr_invoke_i32_batch(context, method, args.data(), 1, 5, result.data()) == 5);
        CHECK(diagnostic() == std::string("invoke: row=0 ") + text);
        for (const auto item : result) CHECK(item == sentinel);
        CHECK(!cached_program(method));
    }

    void depth_limit(const Row& expected) const {
        const int32_t args[] = {7, 64, 1};
        int32_t output[] = {sentinel, sentinel, sentinel};
        const auto* cached = cached_program(methods[bounce]);
        CHECK(novaclr_invoke_i32_batch(context, methods[bounce], args, 1, 3, output) == 7);
        for (const auto item : output) CHECK(item == sentinel);
        const std::string other = sides[1 - side];
        CHECK(diagnostic() == "invoke: row=1 0x06000004 IL_000A: call depth limit [Cycle" +
                              other + ".dll!Ring." + other + ".Bounce]");
        CHECK(cached && cached == cached_program(methods[bounce]));
        CHECK(call(bounce, 63) == expected.back());
    }

    void expired(uint64_t current) const {
        uint64_t handle = UINT64_MAX;
        const auto type = std::string("Ring.") + sides[side];
        CHECK(novaclr_resolve(current, assembly, type.c_str(), names[run], "i32(i32)", &handle) == 2);
        CHECK(handle == UINT64_MAX);
        for (auto method : methods) {
            int32_t value = sentinel;
            CHECK(!cached_program(method));
            CHECK(novaclr_invoke_i32(current, method, inputs.data(), 1, &value) == 2);
            CHECK(value == sentinel);
            Row result{};
            result.fill(sentinel);
            CHECK(novaclr_invoke_i32_batch(current, method, inputs.data(), 1, 5, result.data()) == 2);
            for (const auto item : result) CHECK(item == sentinel);
        }
    }
};

std::vector<uint8_t> read_image(const std::string& path, int side) {
    std::ifstream file(path + "/Cycle" + sides[side] + ".dll", std::ios::binary);
    std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
    CHECK(!bytes.empty() && bytes.size() < 65536);
    return bytes;
}

uint64_t register_image(uint64_t context, const std::string& path, int side) {
    const auto bytes = read_image(path, side);
    uint64_t assembly = 0;
    CHECK(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) == 0);
    CHECK(assembly);
    return assembly;
}

Image load(uint64_t context, const std::string& path, int side) {
    Image image{context, side, register_image(context, path, side)};
    for (int i = 0; i < members; ++i) image.methods[i] = image.resolve(i);
    return image;
}

void failed_load(const Image& image) {
    const uint8_t truncated[] = {'M', 'Z'};
    uint64_t handle = UINT64_MAX;
    const auto* cached = cached_program(image.methods[leaf]);
    CHECK(novaclr_load(image.context, truncated, sizeof truncated, &handle) == 3);
    CHECK(handle == UINT64_MAX && cached && cached == cached_program(image.methods[leaf]));
}

void cycle(const std::string& root, const std::array<Pair, 2>& observations, int g,
           std::vector<Image>& retired) {
    const int peer = 1 - g;
    const auto pair = root + "/" + std::to_string(g);
    const auto other = root + "/" + std::to_string(peer);
    const auto& expected = observations[g];
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    const auto first = load(context, pair, g);
    for (const auto& old : retired) old.expired(context);
    first.verify(leaf, expected[g][leaf], 1);
    failed_load(first);
    for (int member : {run, relay, bounce}) first.reject(member, "unsupported MemberRef call", first, member);
    CHECK(first.call(advance, changes[0]) == expected[g][advance][0]);

    // The v2 caller can reach the unique v1 leaf. Its round trip still
    // needs v1 of its own assembly, which is not registered yet.
    const auto decoy = load(context, root + "/decoy", peer);
    first.invalidated();
    first.reject(run, "unresolved linked MemberRef", first, run);
    decoy.reject(run, "assembly: missing identity", first, relay);
    const int32_t decoy_salt = peer == 0 ? 83 : 97;
    CHECK(decoy.call(leaf, 0) == decoy_salt);
    CHECK(decoy.call(relay, 0) == (decoy_salt ^ expected[g][leaf][0]));
    CHECK(first.call(advance, changes[1]) == expected[g][advance][1]);

    const auto second = load(context, pair, peer);
    first.invalidated();
    decoy.invalidated();
    CHECK(second.call(advance, changes[0]) == expected[peer][advance][0]);
    CHECK(second.call(advance, changes[1]) == expected[peer][advance][1]);
    for (const auto& image : {first, second}) {
        const auto& values = expected[image.side];
        image.verify(run, values[run], 3);
        image.verify(relay, values[relay], 2);
        image.verify(leaf, values[leaf], 1);
        image.verify(bounce, values[bounce], 2);
        image.depth_limit(values[bounce]);
        CHECK(image.call(advance, changes[2]) == values[advance][2]);
    }

    // A second v1 definition invalidates both directions. Explicit callers
    // must still be able to reference the unique first image's leaf.
    const auto duplicate = load(context, other, peer);
    first.invalidated();
    second.invalidated();
    CHECK(second.methods[relay] != duplicate.methods[relay]);
    second.verify(relay, expected[peer][relay], 2);
    const auto other_salt = observations[peer][peer][leaf][0];
    Row mixed{};
    for (size_t i = 0; i < mixed.size(); ++i) mixed[i] = expected[g][leaf][i] ^ other_salt;
    duplicate.verify(relay, mixed, 2);
    CHECK(duplicate.call(advance, 1) == 1);
    first.reject(run, "unresolved linked MemberRef", first, run);
    for (const auto& image : {second, duplicate, decoy}) {
        image.reject(run, "assembly: ambiguous identity", first, relay);
        image.reject(bounce, "assembly: ambiguous identity", first, bounce);
    }
    for (const auto& image : {first, second}) {
        CHECK(image.call(advance, changes[3]) == expected[image.side][advance][3]);
        CHECK(image.call(advance, changes[4]) == expected[image.side][advance][4]);
    }
    // Byte-identical loads have equal MVID and token but distinct handles
    // and private statics. They cannot be disambiguated by AssemblyRef.
    const auto copy = load(context, pair, peer);
    second.invalidated();
    duplicate.invalidated();
    CHECK(copy.methods[relay] != second.methods[relay]);
    copy.verify(relay, expected[peer][relay], 2);
    second.verify(relay, expected[peer][relay], 2);
    CHECK(copy.call(advance, 0) == 0 && second.call(advance, 0) == 6);
    first.reject(run, "unresolved linked MemberRef", first, run);
    copy.reject(run, "assembly: ambiguous identity", first, relay);

    // All five assembly slots have been filled again on the second pass.
    for (const auto& old : retired) old.expired(context);
    CHECK(novaclr_destroy(context) == 0);
    retired = {first, second, decoy, duplicate, copy};
    for (const auto& image : retired) image.expired(context);
}

// The public registry has one live owner. Independently exercise two
// simultaneous internal contexts and reload one from the other's exact bytes.
void load_contexts(const std::string& root, const std::array<Pair, 2>& expected) {
    using namespace novaclr::vm::loading;
    const std::vector<std::string> platform{
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"};
    LoadContext first, second;
    const auto old = first.load({read_image(root + "/0", 0), read_image(root + "/0", 1)}, platform);
    const auto left = first.resolve(old, "Ring.Left");
    const auto peer = second.load({read_image(root + "/1", 1), read_image(root + "/1", 0)}, platform);
    const auto fresh = second.resolve(second.dependency(peer, 2), "Ring.Left");
    CHECK(!first.same_type(left, second, fresh));
    CHECK(first.describe(left).mvid != second.describe(fresh).mvid);
    const auto verify = [&](const LoadContext& context, const TypeHandle& type, const Row& row) {
        for (size_t i = 0; i < inputs.size(); ++i) {
            int32_t value = sentinel;
            CHECK(context.invoke_i32(type, "Run", "i32(i32)", &inputs[i], 1, value) == 0);
            CHECK(value == row[i]);
        }
    };
    const auto stale = [](const LoadContext& context, const TypeHandle& type) {
        int32_t value = sentinel;
        CHECK(context.invoke_i32(type, "Run", "i32(i32)", inputs.data(), 1, value) == 2);
        CHECK(value == sentinel);
    };
    verify(first, left, expected[0][0][run]);
    verify(second, fresh, expected[1][0][run]);
    stale(second, left);
    CHECK(first.unload() == 0);
    stale(first, left);
    verify(second, fresh, expected[1][0][run]);
    const auto again = first.load({read_image(root + "/1", 0), read_image(root + "/1", 1)}, platform);
    const auto copy = first.resolve(first.dependency(first.dependency(again, 2), 2), "Ring.Left");
    CHECK(first.describe(copy).mvid == second.describe(fresh).mvid);
    CHECK(!first.same_type(copy, second, fresh));
    stale(first, left);
    stale(first, fresh);
    CHECK(second.unload() == 0);
    stale(second, fresh);
    verify(first, copy, expected[1][0][run]);
    CHECK(first.unload() == 0);
    stale(first, copy);
}

void closed_identity(const std::string& path) {
    using namespace novaclr::metadata;
    namespace typed = novaclr::vm::typed;
    const auto bytes = read_image(path, 0);
    const auto image = parse_image(bytes.data(), bytes.size());
    auto source = std::make_shared<typed::Module>(image);
    AssemblyCatalog catalog;
    const auto add = [&](int side) {
        const auto raw = read_image(path, side);
        const PeView pe(raw);
        const Tables tables(pe);
        return catalog.add_view(pe, tables);
    };
    const auto requested = add(1);
    const auto declared = add(2);
    catalog.add_view(source, &image);
    add(0);
    try {
        // The second MethodSpec names Right.Inherited<int>, defined on Owner.
        const auto target = typed::linked_method_spec(*source, image.methods.at(6), 0x2b000002u, {}, catalog);
        CHECK(target.referenced_module == requested && target.declaring_module == declared);
        CHECK(target.method_token == 0x06000006u);
        CHECK(target.arguments.size() == 1 && target.arguments[0].kind == ElementType::I4);
    } catch (const ParseError& error) {
        std::fprintf(stderr, "closed identity %d: %s\n", error.status, error.reason);
        CHECK(false);
    }
}

void closed_calls(const std::string& path, const Closed& expected) {
    // A byte-identical copy outside the catalog must not identify a sender.
    using namespace novaclr::metadata;
    const auto bytes = read_image(path, 0);
    const PeView pe(bytes);
    const Tables tables(pe);
    AssemblyCatalog catalog;
    catalog.add_view(pe, tables);
    catalog.add_view(pe, tables);
    for (size_t index : {0u, 1u}) {
        const auto& view = catalog.open(index);
        CHECK(catalog.find_source(view.pe, view.tables) == index);
    }
    try {
        (void)catalog.find_source(pe, tables);
        CHECK(false);
    } catch (const ParseError& error) {
        CHECK(error.status == 4);
    }

    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    const auto sender = [&] {
        const auto left = load(context, path, 0);
        std::array<uint64_t, 3> methods{};
        for (size_t i = 0; i < methods.size(); ++i)
            CHECK(novaclr_resolve(context, left.assembly, "Ring.Left", closed_names[i], "i32(i32)", &methods[i]) == 0);
        return methods;
    };
    const auto check_call = [&](uint64_t method, int32_t result, const char* error = nullptr) {
        const int32_t input = 3;
        int32_t value = sentinel;
        CHECK(novaclr_invoke_i32(context, method, &input, 1, &value) == (error ? 5 : 0));
        CHECK(value == (error ? sentinel : result));
        if (error) CHECK(diagnostic().find(error) != std::string::npos);
    };
    load(context, path, 2);
    load(context, path, 1);
    const auto first = sender();
    for (size_t i = 0; i < first.size(); ++i) check_call(first[i], expected[i]);
    const auto second = sender();
    CHECK(first[0] != second[0]);
    for (const auto& methods : {first, second}) {
        check_call(methods[0], expected[0]);
        check_call(methods[1], expected[1]);
        check_call(methods[2], 0, "0x06000007 IL_0001: assembly: ambiguous identity [CycleOwner.dll!Ring.Owner.Return]");
    }
    load(context, path, 2);
    for (const auto& methods : {first, second})
        check_call(methods[1], 0, "0x06000007 IL_0002: unsupported call reference [CycleLeft.dll!Ring.Left.Inherited]");
    CHECK(novaclr_destroy(context) == 0);
}

void forwarded_identity(const std::string& root) {
    using namespace novaclr::metadata;
    namespace typed = novaclr::vm::typed;
    const auto bytes = read_image(root + "/forward", 0);
    const auto image = parse_image(bytes.data(), bytes.size());
    auto source = std::make_shared<typed::Module>(image);
    AssemblyCatalog catalog;
    const auto add = [&](const char* group, int side) {
        const auto raw = read_image(root + "/" + group, side);
        const PeView pe(raw);
        const Tables tables(pe);
        return catalog.add_view(pe, tables);
    };
    const auto right = add("closed", 1);
    const auto owner = add("closed", 2);
    const auto head = add("forward", 3);
    add("forward", 4);
    const auto other = add("alternate", 0);
    const auto sender = catalog.add_view(source, &image);
    CHECK(other != sender);
    for (const auto key : {sender, other}) {
        const auto tag = catalog.resolve_scope(key, 0, "Ring.Tag");
        CHECK(tag.module == key && tag.type_rid == 3);
    }
    // Only a genuine AssemblyRef may follow the ExportedType in Head.
    CHECK(catalog.resolve_scope(sender, 2, "Ring.Right").module == right);
    try {
        (void)catalog.resolve_scope(head, 0, "Ring.Right");
        CHECK(false);
    } catch (const ParseError& error) {
        CHECK(error.status == 4 && error.offset && std::string(error.reason) == "assembly: forwarded local type");
    }
    try {
        (void)catalog.resolve(sender, 0, "Ring.Tag");
        CHECK(false);
    } catch (const ParseError& error) {
        CHECK(error.status == 3);
    }
    const auto bind = [&](uint32_t i) {
        return typed::linked_method_spec(*source, image.methods.at(5 + i), 0x2b000001u + i, {}, catalog);
    };
    try {
        for (uint32_t i = 0; i < 4; ++i) {
            const auto closed = bind(i);
            CHECK(closed.origin.mvid == image.mvid && closed.arguments_from_source);
            CHECK(closed.referenced_module == right && closed.declaring_module == (i < 2 ? right : owner));
            CHECK(closed.hierarchy.size() == (i < 2 ? 1u : 2u) && closed.method_token == 0x06000006u);
            CHECK(closed.arguments.size() == 1 && closed.arguments[0].kind == ElementType::ValueType);
            CHECK(closed.arguments[0].type_token == (i % 2 ? 0x01000003u : 0x02000003u));
        }
    } catch (const ParseError& error) {
        std::fprintf(stderr, "forwarded identity %d: %s\n", error.status, error.reason);
        CHECK(false);
    }
    add("forward", 4);
    try {
        (void)bind(3);
        CHECK(false);
    } catch (const ParseError& error) {
        CHECK(error.status == 4 && error.offset && std::string(error.reason) == "assembly: ambiguous identity");
    }
}

void forwarded_calls(const std::string& root, const Forwarded& expected) {
    uint64_t context = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0);
    register_image(context, root + "/closed", 2);
    register_image(context, root + "/closed", 1);
    register_image(context, root + "/forward", 3);
    std::array<std::array<uint64_t, 4>, 2> methods{};
    for (size_t g = 0; g < methods.size(); ++g) {
        const auto sender = register_image(context, root + "/" + groups[g], 0);
        for (size_t i = 0; i < methods[g].size(); ++i)
            CHECK(novaclr_resolve(context, sender, "Ring.Left", wrappers[i], "i32(i32)", &methods[g][i]) == 0);
    }
    const auto check = [&](bool bound) {
        const int32_t input = 3;
        for (size_t g = 0; g < methods.size(); ++g) {
            for (size_t i = 0; i < methods[g].size(); ++i) {
                int32_t value = sentinel;
                CHECK(novaclr_invoke_i32(context, methods[g][i], &input, 1, &value) == (bound ? 0 : 5));
                CHECK(value == (bound ? expected[g][i] : sentinel));
                if (!bound) {
                    const auto site = std::string("IL_0005: unsupported call reference [CycleLeft.dll!Ring.Left.") +
                                      wrappers[i] + "]";
                    CHECK(diagnostic().find(site) != std::string::npos);
                }
            }
        }
    };
    check(false);
    register_image(context, root + "/forward", 4);
    check(true);
    register_image(context, root + "/forward", 0);
    check(true);
    register_image(context, root + "/forward", 4);
    check(false);
    CHECK(novaclr_destroy(context) == 0);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 3 && novaclr_abi_version() == NOVACLR_ABI_V1);
    Closed closed{};
    Forwarded forwarded{};
    const auto expected = read_rows(argv[2], closed, forwarded);
    std::vector<Image> retired;
    for (int generation = 0; generation < 2; ++generation) cycle(argv[1], expected, generation, retired);
    load_contexts(argv[1], expected);
    closed_calls(std::string(argv[1]) + "/closed", closed);
    closed_identity(std::string(argv[1]) + "/closed");
    forwarded_identity(argv[1]);
    forwarded_calls(argv[1], forwarded);
    std::puts("Registered cycles generations=2 directions=4 rows=100");
    std::puts("LoadContext cycles owners=2 loads=3 rows=20 stale=6");
    std::puts("Closed calls targets=3 senders=2");
    std::puts("Forwarded calls hops=2 rows=8");
    return 0;
}
