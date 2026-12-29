#include "vm/loading/load_context.h"
#include "metadata/tables.h"
#include "ir/program.h"
#include "interp/execute.h"
#include "metadata/member_ref.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace novaclr::vm::loading;
using Bytes = std::vector<uint8_t>;
using Mvid = std::array<uint8_t, 16>;
constexpr int32_t sentinel = 0x12345678;
constexpr uint32_t evaluate = 0x06000001;
constexpr uint32_t builtin = 0x06000002;
constexpr uint32_t combine = 0x06000003;
constexpr const char* unary = "i32(i32)";
constexpr const char* binary = "i32(i32,i32)";

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "linked test failed at line %d: %s\n", __LINE__, #expr); \
        std::exit(EXIT_FAILURE); \
    } \
} while (0)

Bytes read_dll(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    CHECK(file);
    return {std::istreambuf_iterator<char>(file), {}};
}

template<class Range>
std::string hex(const Range& id) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    for (const uint8_t b : id) {
        result += digits[b >> 4];
        result += digits[b & 15];
    }
    return result;
}

struct Chain {
    TypeHandle root;
    TypeHandle middle;
    TypeHandle leaf;
    TypeHandle boundary;
    Mvid root_id;
    Mvid middle_id;
    Mvid leaf_id;
};

Chain load(LoadContext& context, const std::string& path, std::ifstream& rows) {
    // Supply the dependencies out of order, then discard all caller-owned bytes.
    const auto root = context.load(
        {read_dll(path + "/Root.dll"), read_dll(path + "/Leaf.dll"), read_dll(path + "/Middle.dll")},
        {"System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"});
    uint32_t middle_rid, leaf_rid;
    std::string root_id, middle_id, leaf_id;
    CHECK(rows >> middle_rid >> leaf_rid >> root_id >> middle_id >> leaf_id);
    const auto middle = context.dependency(root, middle_rid);
    const auto leaf = context.dependency(middle, leaf_rid);
    Chain chain{};
    chain.root = context.resolve(root, "Linked.Root");
    chain.boundary = context.resolve(root, "Linked.RootBoundary");
    chain.middle = context.resolve(middle, "Linked.Middle");
    chain.leaf = context.resolve(leaf, "Linked.Leaf");
    chain.root_id = context.describe(chain.root).mvid;
    chain.middle_id = context.describe(chain.middle).mvid;
    chain.leaf_id = context.describe(chain.leaf).mvid;
    CHECK(hex(chain.root_id) == root_id && hex(chain.middle_id) == middle_id &&
          hex(chain.leaf_id) == leaf_id);
    CHECK(root_id != middle_id && root_id != leaf_id && middle_id != leaf_id);
    return chain;
}

void check_location(const InvocationError& error, const Mvid& id, uint32_t token, uint32_t offset) {
    if (error.mvid != id || error.token != token || error.il_offset != offset) {
        std::fprintf(stderr, "expected %s %08X IL_%04X, got %s %08X IL_%04X\n",
                     hex(id).c_str(), token, offset, hex(error.mvid).c_str(),
                     error.token, error.il_offset);
        std::exit(EXIT_FAILURE);
    }
}

void compare(const LoadContext& context, const Chain& chain, std::ifstream& rows, bool alternate) {
    unsigned count = 0, overflows = 0, missing = 0;
    std::string module, name, outcome;
    int32_t args[2], expected;
    while (rows >> module) {
        CHECK(rows >> name >> args[0] >> args[1] >> outcome >> expected);
        CHECK(module == "Root" || module == "Middle" || module == "Leaf");
        const auto& type = module == "Root" ? chain.root : module == "Middle" ? chain.middle : chain.leaf;
        const bool pair = name == "Combine";
        InvocationError error{};
        int32_t value = sentinel;
        const auto status = context.invoke_i32(type, name, pair ? binary : unary, args, pair ? 2 : 1,
                                                value, 1000, 3, &error);
        const int32_t expected_status = outcome == "ok" ? 0 : outcome == "overflow" ? 6 : 4;
        if (status != expected_status || value != (status ? sentinel : expected)) {
            std::fprintf(stderr, "%s.%s(%d,%d) expected %s %d got status=%d value=%d "
                         "%s %08X IL_%04X\n", module.c_str(), name.c_str(), args[0], args[1],
                         outcome.c_str(), expected, status, value, hex(error.mvid).c_str(),
                         error.token, error.il_offset);
            std::exit(EXIT_FAILURE);
        }
        if (status == 6) {
            check_location(error, chain.leaf_id, name == "Builtin" ? builtin : evaluate, 2);
            ++overflows;
        } else if (status == 4) {
            CHECK(outcome == "missing");
            check_location(error, chain.middle_id, evaluate, 1);
            ++missing;
        }
        ++count;
    }
    CHECK(rows.eof() && count == (alternate ? 2u : 221u));
    CHECK(overflows == (alternate ? 0u : 101u) && missing == (alternate ? 1u : 0u));
}

void check_platform(const LoadContext& context, const Chain& chain, const std::string& path) {
    std::ifstream rows(path + "/platform.txt");
    uint32_t abs_token, log_token;
    CHECK(rows >> abs_token >> log_token);
    CHECK((abs_token >> 24) == 6 && (log_token >> 24) == 6 && abs_token != log_token);
    std::string module, name, outcome;
    int32_t x, unused, expected;
    unsigned rejected = 0, returned = 0, thrown = 0;
    InvocationError error{};
    while (rows >> module) {
        CHECK(rows >> name >> x >> unused >> outcome >> expected);
        CHECK(module == "RootBoundary" && unused == 0);
        int32_t value = sentinel;
        const auto status = context.invoke_i32(chain.boundary, name, unary, &x, 1, value, 100, 3, &error);
        const int32_t wanted = name == "Abs" ? 5 : outcome == "range" ? 6 : 0;
        if (status != wanted || value != (status ? sentinel : expected)) {
            std::fprintf(stderr, "platform %s(%d) expected status=%d value=%d got %d %d %s %08X IL_%04X\n",
                         name.c_str(), x, wanted, wanted ? sentinel : expected, status, value,
                         hex(error.mvid).c_str(), error.token, error.il_offset);
            std::exit(EXIT_FAILURE);
        }
        if (name == "Abs") {
            // The platform supplies only an identity. The oracle can execute
            // CoreLib, but this context must not revive the retired binding.
            CHECK(outcome == (x == INT32_MIN ? "overflow" : "ok"));
            check_location(error, chain.leaf_id, abs_token, 1);
            ++rejected;
        } else {
            CHECK(name == "Log2");
            if (outcome == "range") {
                check_location(error, chain.leaf_id, log_token, 1);
                ++thrown;
            } else {
                CHECK(outcome == "ok");
                ++returned;
            }
        }
    }
    CHECK(rows.eof() && rejected == 13 && returned == 8 && thrown == 5);
    // Missing code is detected while binding, even before the first step.
    constexpr int32_t input = -4;
    int32_t value = sentinel;
    CHECK(context.invoke_i32(chain.boundary, "Abs", unary, &input, 1, value, 0, 1, &error) == 5);
    CHECK(value == sentinel);
    check_location(error, chain.leaf_id, abs_token, 1);
}

void check_limits(const LoadContext& context, const Chain& chain) {
    // Ordered instruction boundaries confirmed by the separate CLI oracle.
    struct Site {
        const Mvid& module;
        uint32_t offset;
    };
    const auto& r = chain.root_id;
    const auto& m = chain.middle_id;
    const auto& l = chain.leaf_id;
    const Site path[] = {{r, 0}, {r, 1}, {m, 0}, {m, 1}, {l, 0}, {l, 1}, {l, 2},
                         {l, 3}, {m, 6}, {m, 7}, {m, 8}, {r, 6}, {r, 7}, {r, 8}};
    const int32_t args[] = {4, 5};
    int32_t value = sentinel;
    InvocationError error{};
    for (size_t i = 0; i < std::size(path); ++i) {
        CHECK(context.invoke_i32(chain.root, "Evaluate", unary, args, 1, value, i, 3, &error) == 7);
        CHECK(value == sentinel);
        check_location(error, path[i].module, evaluate, path[i].offset);
    }
    for (uint32_t depth : {1u, 2u}) {
        CHECK(context.invoke_i32(chain.root, "Evaluate", unary, args, 1, value, 14, depth, &error) == 7);
        CHECK(value == sentinel);
        check_location(error, depth == 1 ? r : m, evaluate, 1);
    }
    CHECK(context.invoke_i32(chain.root, "Evaluate", unary, args, 1, value, 14, 3) == 0);
    CHECK(value == 16);
    value = sentinel;
    // The second call must see the budget already spent by the first one.
    CHECK(context.invoke_i32(chain.root, "Combine", binary, args, 2, value, 15, 3, &error) == 7);
    CHECK(value == sentinel);
    check_location(error, l, evaluate, 0);
    CHECK(context.invoke_i32(chain.root, "Combine", binary, args, 2, value, 23, 3, &error) == 7);
    CHECK(value == sentinel);
    check_location(error, r, combine, 13);
    CHECK(context.invoke_i32(chain.root, "Combine", binary, args, 2, value, 24, 3) == 0);
    CHECK(value == 41);
}

void check_ownership(LoadContext& left, const Chain& a, LoadContext& right, const Chain& b) {
    const int32_t args[] = {-4, 1};
    int32_t out = sentinel;
    CHECK(left.invoke_i32(a.root, "Evaluate", binary, args, 2, out) == 4);
    CHECK(left.invoke_i32(a.root, "Evaluate", unary, args, 2, out) == 2);
    CHECK(left.invoke_i32(a.root, "Evaluate", unary, nullptr, 1, out) == 2);
    CHECK(left.invoke_i32(a.root, "Evaluate", unary, args, 1, out, 14, 0) == 2);
    CHECK(left.invoke_i32(a.root, "Evaluate", unary, args, 1, out, 14, 65) == 2);
    CHECK(right.invoke_i32(a.root, "Builtin", unary, args, 1, out) == 2);
    CHECK(left.invoke_i32(b.root, "Builtin", unary, args, 1, out) == 2);
    std::thread worker([&] {
        CHECK(left.invoke_i32(a.root, "Builtin", unary, args, 1, out) == 8);
        CHECK(left.unload() == 8);
    });
    worker.join();
    CHECK(out == sentinel);
    CHECK(left.invoke_i32(a.root, "Builtin", unary, args, 1, out) == 0 && out == 1);
    CHECK(left.unload() == 0);
    out = sentinel;
    CHECK(left.invoke_i32(a.root, "Builtin", unary, args, 1, out) == 2 && out == sentinel);
    CHECK(right.invoke_i32(b.root, "Builtin", unary, args, 1, out) == 0 && out == 11);
}

void check_initialization(const std::string& path) {
    const auto images = std::vector<Bytes>{
        read_dll(path + "/Root.dll"), read_dll(path + "/Leaf.dll"), read_dll(path + "/Middle.dll")};
    const std::vector<std::string> platform{
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"};
    std::ifstream metadata(path + "/expected.txt"), oracle(path + "/initialization.txt");
    uint32_t middle_rid, leaf_rid;
    CHECK(metadata >> middle_rid >> leaf_rid);
    std::string tag, name, il;
    size_t position = 0;
    constexpr size_t order[] = {0, 2, 1};
    for (const auto* expected : {"RootInit", "MiddleInit", "LeafInit"}) {
        CHECK(oracle >> tag >> name >> il);
        CHECK(tag == "init" && name == expected && !il.empty());
        const auto& bytes = images[order[position++]];
        const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
        const auto& method = image.methods.at(3);
        CHECK(method.token == 0x06000004 && method.name == ".cctor");
        const auto* begin = image.bytes.data() + method.il_offset;
        CHECK(hex(Bytes(begin, begin + method.il_size)) == il);
    }
    LoadContext context({}, VersionPolicy::Exact, InitializationPolicy::ExplicitI32);
    const auto root = context.load(images, platform);
    const auto middle = context.dependency(root, middle_rid);
    const auto leaf = context.dependency(middle, leaf_rid);
    const auto a = context.resolve(root, "Linked.RootInit");
    const auto b = context.resolve(middle, "Linked.MiddleInit");
    const auto c = context.resolve(leaf, "Linked.LeafInit");
    const auto gate = context.resolve(root, "Linked.RootGate");
    const auto failed = context.resolve(middle, "Linked.MiddleFailure");
    const auto outer = context.resolve(root, "Linked.RootFailure");
    const auto root_id = context.describe(a).mvid;
    const auto middle_id = context.describe(b).mvid;
    const auto leaf_id = context.describe(c).mvid;
    InvocationError error{};
    int32_t out = sentinel;
    auto invoke = [&](const TypeHandle& type, int32_t x, uint64_t budget = 100, uint32_t depth = 8,
                      const char* method = "Read") {
        out = sentinel;
        return context.invoke_i32(type, method, unary, &x, 1, out, budget, depth, &error);
    };
    CHECK(oracle >> tag && tag == "ok");
    const auto matches = [&](const TypeHandle& type, int32_t x, uint64_t budget, uint32_t depth,
                             const char* method = "Read") {
        int32_t expected;
        CHECK(oracle >> expected);
        CHECK(invoke(type, x, budget, depth, method) == 0 && out == expected);
    };
    // Untaken calls are verified but must not run the failing initializer.
    matches(gate, 0, 20, 1, "Choose");
    CHECK(invoke(a, 0, 100, 5) == 7 && out == sentinel);
    check_location(error, leaf_id, 0x06000005, 0);
    CHECK(invoke(a, 0, 0) == 7 && out == sentinel);
    check_location(error, root_id, 0x06000004, 0);
    // Interrupt LeafInit immediately after stsfld. Retry must start at zero.
    CHECK(invoke(a, 0, 8) == 7 && out == sentinel);
    check_location(error, leaf_id, 0x06000004, 13);
    matches(a, 0, 100, 6);
    matches(a, 99, 4, 1);
    matches(b, 10, 4, 1);
    matches(c, 1, 4, 1);
    for (size_t i = 0; i < 4; ++i) {
        std::string cause, cached;
        CHECK(oracle >> tag >> name >> cause >> cached);
        CHECK(tag == "failed" && cause == "OverflowException");
        const auto& type = i < 2 ? gate : i == 2 ? failed : outer;
        CHECK(invoke(type, 1, i == 2 ? 0 : 100, 8, i < 2 ? "Choose" : "Read") == 6);
        CHECK(out == sentinel && error.cached == (cached == "True") && error.cached == (i != 0));
        check_location(error, leaf_id, 0x06000005, 6);
        CHECK(error.initializer_token == 0x06000006);
        CHECK(name == (i == 3 ? "Linked.RootFailure" : "Linked.MiddleFailure"));
        CHECK(error.initializer_mvid == (i == 3 ? root_id : middle_id));
    }
    CHECK(oracle >> tag && tag == "recovery");
    matches(gate, 0, 20, 1, "Choose");
    matches(a, 1, 4, 1);
    CHECK(!(oracle >> tag) && oracle.eof());
    CHECK(invoke(context.resolve(leaf, "Linked.Mutable"), 1) == 5 && out == sentinel);

    LoadContext isolated({}, VersionPolicy::Exact, InitializationPolicy::ExplicitI32);
    const auto other = isolated.resolve(isolated.load(images, platform), "Linked.RootInit");
    int32_t x = 0;
    CHECK(isolated.invoke_i32(other, "Read", unary, &x, 1, out, 4, 1) == 7 && out == sentinel);
    CHECK(context.unload() == 0);
    const auto rebound = context.load(images, platform);
    CHECK(invoke(a, 0) == 2);
    CHECK(invoke(context.resolve(rebound, "Linked.RootInit"), 0, 4, 1) == 7);
    CHECK(invoke(context.resolve(rebound, "Linked.RootGate"), 1, 100, 8, "Choose") == 6);
    CHECK(!error.cached && error.initializer_mvid == middle_id && out == sentinel);
    LoadContext disabled;
    const auto blocked = disabled.resolve(disabled.load(images, platform), "Linked.RootInit");
    CHECK(disabled.invoke_i32(blocked, "Read", unary, &x, 1, out) == 5);

    // Change only the native verifier's copy. No malformed input enters CLR.
    const auto original = novaclr::metadata::parse_image(images[1].data(), images[1].size());
    const auto& init = original.methods.at(3);
    const auto& read = original.methods.at(4);
    // The ordinary scalar compiler has no static storage capability.
    try {
        (void)novaclr::ir::compile(original, read);
        CHECK(false);
    } catch (const novaclr::ir::Error& error_at_read) {
        CHECK(error_at_read.status == 5 && error_at_read.token == read.token && !error_at_read.image);
    }
    CHECK(init.il_size == 14 && read.il_size == 8);
    CHECK(images[1].at(init.il_offset + 8) == 0x80 && images[1].at(read.il_offset) == 0x7e);
    for (int test = 0; test < 3; ++test) {
        auto altered = images;
        auto& bytes = altered[1];
        if (test == 0) {
            bytes.at(read.il_offset + 1) = 2; // FieldDef in another type
        } else if (test == 1) {
            bytes.at(read.il_offset) = 0x80; // stsfld outside the initializer
        } else {
            std::fill_n(bytes.data() + init.il_offset + 8, 5, uint8_t{}); // nonempty void ret
        }
        LoadContext invalid({}, VersionPolicy::Exact, InitializationPolicy::ExplicitI32);
        const auto invalid_root = invalid.load(altered, platform);
        const auto invalid_type = invalid.resolve(invalid_root, "Linked.RootInit");
        out = sentinel;
        CHECK(invalid.invoke_i32(invalid_type, "Read", unary, &x, 1, out, 100, 8, &error) ==
              (test == 2 ? 3 : 5));
        CHECK(out == sentinel && !error.cached);
        check_location(error, leaf_id, test == 2 ? 0x06000004 : 0x06000005, test == 2 ? 13 : 0);
    }
    std::puts("NovaCLR linked initialization: 3 DLLs, cold paths, failure cache, isolation and recovery OK");
}

const std::vector<std::string> runtime{
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"};

void check_fields(const std::string& path) {
    LoadContext context({}, VersionPolicy::Exact, InitializationPolicy::ExplicitI32);
    const auto leaf = context.load({read_dll(path + "/Leaf.dll")}, runtime);
    std::ifstream oracle(path + "/fields.txt");
    InvocationError error;
    int32_t out = sentinel;
    const auto invoke = [&](const char* name, const char* method, int32_t input, uint32_t depth) {
        const auto type = context.resolve(leaf, std::string("Linked.") + name);
        out = sentinel;
        return context.invoke_i32(type, method, unary, &input, 1, out, 100, depth, &error);
    };
    const auto compare_value = [&](const char* name, const char* method, int32_t input, uint32_t depth) {
        int32_t expected;
        CHECK(oracle >> expected);
        CHECK(invoke(name, method, input, depth) == 0 && out == expected);
    };
    std::string tag;
    CHECK(oracle >> tag && tag == "recursive");
    compare_value("Recursive", "Read", 2, 3);
    compare_value("RecursiveA", "Read", 3, 5);
    compare_value("RecursiveB", "Read", 7, 1);
    CHECK(oracle >> tag && tag == "deferred");
    compare_value("Deferred", "Choose", 0, 1);
    CHECK(invoke("Deferred", "Choose", 2, 1) == 7 && out == sentinel);
    compare_value("Deferred", "Choose", 2, 4);
    compare_value("Deferred", "Choose", 5, 1);
    CHECK(oracle >> tag && tag == "skip");
    compare_value("DeferredFailure", "Choose", 0, 1);
    for (int i = 0; i < 2; ++i) {
        std::string type, cause, reused;
        CHECK(oracle >> tag >> type >> cause >> reused);
        CHECK(tag == "failed" && type == "Linked.DeferredFailure" && cause == "OverflowException");
        CHECK(invoke("DeferredFailure", "Choose", 1, 4) == 6 && out == sentinel);
        CHECK(error.token == 0x06000005 && error.il_offset == 6 && error.initializer_token != 0);
        CHECK(error.cached == (reused == "True") && error.cached == (i != 0));
    }
    CHECK(oracle >> tag && tag == "after");
    compare_value("DeferredFailure", "Choose", 0, 1);
    CHECK(!(oracle >> tag) && oracle.eof());
    std::puts("NovaCLR linked fields: recursive visibility, deferred first use and cached failure OK");
}

uint32_t reference(const Bytes& bytes, const std::string& name) {
    const novaclr::metadata::PeView pe(bytes);
    const novaclr::metadata::Tables tables(pe);
    for (uint32_t rid = 1; rid <= tables.count(35); ++rid) {
        if (tables.string(tables.get(35, rid, 6)) == name) {
            return rid;
        }
    }
    return 0;
}

void check_module(const std::string& path, bool failing) {
    const std::vector<Bytes> images{read_dll(path + "/ModuleCaller.dll"),
                                    read_dll(path + "/ModuleTarget.dll"), read_dll(path + "/Leaf.dll")};
    const auto image = novaclr::metadata::parse_image(images[1].data(), images[1].size());
    const auto& init = image.methods.front();
    CHECK(init.type == "<Module>" && init.name == ".cctor" && init.token == 0x06000001);
    const auto target_ref = reference(images[0], "ModuleTarget");
    const auto leaf_ref = reference(images[1], "Leaf");
    CHECK(target_ref && leaf_ref);
    LoadContext context({}, VersionPolicy::Exact, InitializationPolicy::ExplicitI32);
    const auto caller = context.load(images, runtime);
    const auto target = context.dependency(caller, target_ref);
    const auto entry = context.resolve(caller, "Linked.ModuleCaller");
    const auto actual = context.resolve(target, "Linked.ModuleTarget");
    const auto leaf = context.resolve(context.dependency(target, leaf_ref), "Linked.LeafInit");
    const auto leaf_id = context.describe(leaf).mvid;
    std::ifstream oracle(path + "/modules.txt");
    int32_t out = sentinel;
    InvocationError error;
    const auto invoke = [&](const TypeHandle& type, const char* method, int32_t input,
                            uint64_t budget = 100, uint32_t depth = 7) {
        out = sentinel;
        const auto status = context.invoke_i32(type, method, unary, &input, 1, out, budget, depth, &error);
        if (status && status != 6 && status != 7) {
            std::fprintf(stderr, "module %s status=%d MVID=%s token=%08X IL=%04X\n",
                         method, status, hex(error.mvid).c_str(), error.token, error.il_offset);
        }
        return status;
    };
    std::string tag;
    int32_t expected;
    CHECK(oracle >> tag >> expected && tag == "skip");
    CHECK(invoke(entry, "Choose", 0, 20, 1) == 0 && out == expected);
    // Before entry to a type with its own .cctor, the module executes first.
    CHECK(invoke(actual, "Read", 0, 0) == 7 && out == sentinel);
    check_location(error, image.mvid, init.token, 0);
    CHECK(invoke(entry, "Choose", 3, 100, 6) == 7 && out == sentinel);
    check_location(error, leaf_id, 0x06000005, 0);
    for (int32_t x : {3, 5, 7}) {
        const auto status = invoke(entry, x == 5 ? "Other" : "Choose", x);
        if (failing) {
            std::string type, cause, reused;
            CHECK(oracle >> tag >> type >> cause >> reused);
            CHECK(tag == "failed" && type == "<Module>" && cause == "OverflowException");
            CHECK(status == 6 && out == sentinel);
            check_location(error, leaf_id, 0x06000005, 6);
            CHECK(error.initializer_token == init.token && error.initializer_mvid == image.mvid);
            CHECK(error.cached == (reused == "True") && error.cached == (x != 3));
        } else {
            CHECK(oracle >> tag >> expected && tag == "module");
            CHECK(status == 0 && out == expected);
        }
    }
    int32_t independent;
    CHECK(oracle >> tag >> expected >> independent && tag == "after");
    CHECK(invoke(entry, "Choose", 0, 20, 1) == 0 && out == expected);
    CHECK(invoke(leaf, "Read", 1, 4, 1) == 0 && out == independent);
    CHECK(!(oracle >> tag) && oracle.eof());
    if (failing) {
        CHECK(invoke(actual, "Read", 0, 0, 1) == 6 && error.cached);
    } else {
        CHECK(invoke(actual, "Read", 0, 4, 1) == 0 && out == 7);
    }
    CHECK(context.unload() == 0);
    const auto fresh = context.load(images, runtime);
    const auto fresh_entry = context.resolve(fresh, "Linked.ModuleCaller");
    CHECK(invoke(fresh_entry, "Choose", 3) == (failing ? 6 : 0) && !error.cached);
    LoadContext closed;
    const auto blocked = closed.resolve(closed.load(images, runtime), "Linked.ModuleCaller");
    int32_t x = 3;
    CHECK(closed.invoke_i32(blocked, "Choose", unary, &x, 1, out) == 5);
    if (!failing) {
        // A module .cctor cannot invoke an arbitrary non-void MethodDef as
        // its initializer helper. Only change the native verifier's copy.
        CHECK(init.il_size == 6 && image.bytes.at(init.il_offset) == 0x28);
        const auto wrong = std::find_if(image.methods.begin(), image.methods.end(), [](const auto& method) {
            return method.type == "Linked.ModuleTarget" && method.name == "Read";
        });
        CHECK(wrong != image.methods.end());
        auto invalid = images;
        for (unsigned i = 0; i < 4; ++i) {
            invalid[1].at(init.il_offset + 1 + i) = static_cast<uint8_t>(wrong->token >> (i * 8));
        }
        LoadContext rejected({}, VersionPolicy::Exact, InitializationPolicy::ExplicitI32);
        const auto root = rejected.resolve(rejected.load(invalid, runtime), "Linked.ModuleCaller");
        out = sentinel;
        CHECK(rejected.invoke_i32(root, "Choose", unary, &x, 1, out, 100, 7, &error) == 5);
        CHECK(!error.cached && out == sentinel);
        check_location(error, image.mvid, init.token, 0);
    }
    std::puts(failing ? "NovaCLR linked module: cached module error OK" :
                        "NovaCLR linked module: ordered module and type initialization OK");
}

const novaclr::metadata::Method& definition(const novaclr::metadata::Image& image,
                                           const std::string& type, const std::string& name) {
    const auto found = std::find_if(image.methods.begin(), image.methods.end(), [&](const auto& method) {
        return method.type == type && method.name == name;
    });
    CHECK(found != image.methods.end());
    return *found;
}

void compare_multiple(const LoadContext& context, const TypeHandle& entry, const std::string& path,
                      const novaclr::metadata::Image& bridge, bool alternate) {
    std::ifstream rows(path + "/multiple.txt");
    std::string name, outcome;
    int32_t args[2], expected;
    unsigned count = 0, missing = 0, constrained = 0;
    while (rows >> name) {
        CHECK(rows >> args[0] >> args[1] >> outcome >> expected);
        const bool pair = name != "Three";
        int32_t out = sentinel;
        InvocationError error{};
        const auto status = context.invoke_i32(entry, name, pair ? binary : unary, args, pair ? 2 : 1,
                                                out, 300, 12, &error);
        const int32_t wanted = outcome == "ok" ? 0 : outcome == "missing" ? 4 : 5;
        if (status != wanted || out != (status ? sentinel : expected)) {
            std::fprintf(stderr, "%s(%d,%d) expected %s %d got %d %d %s %08X IL_%04X\n",
                         name.c_str(), args[0], args[1], outcome.c_str(), expected, status, out,
                         hex(error.mvid).c_str(), error.token, error.il_offset);
            std::exit(EXIT_FAILURE);
        }
        if (status) {
            CHECK(alternate);
            const bool cached = name == "PairCached";
            const auto& method = definition(bridge, "Linked.MiddleGeneric", cached ? "ForwardTwo" : name);
            check_location(error, bridge.mvid, method.token, cached ? 1 : 2);
            if (status == 4) {
                CHECK(name == "First" || cached);
                ++missing;
            } else {
                CHECK(name == "Pair" && outcome == "constraint");
                ++constrained;
            }
        }
        ++count;
    }
    CHECK(rows.eof() && count == 117);
    CHECK(missing == (alternate ? 26u : 0u) && constrained == (alternate ? 13u : 0u));
}

void check_optional_linker(const novaclr::metadata::Image& middle, const novaclr::metadata::Image& leaf) {
    using namespace novaclr;
    using metadata::Image;
    using metadata::Method;
    struct Probe {
        const Image& middle;
        const Image& leaf;
        unsigned lookups = 0;
        unsigned entries = 0;
        unsigned selections = 0;
    } probe{middle, leaf};
    ir::Linker linker;
    linker.user = &probe;
    linker.resolve = [](void* user, const Image& caller, uint32_t, const metadata::MemberIdentity& ref,
                        const Image*& target, const Method*& method) -> int32_t {
        auto& state = *static_cast<Probe*>(user);
        CHECK(++state.lookups == 1);
        if (&caller == &state.leaf) {
            CHECK(ref.type == "System.Int32" && ref.name == "PopCount");
            return 0; // Let the normal intrinsic resolver handle this site.
        }
        CHECK(&caller == &state.middle && ref.type == "Linked.Leaf" && ref.name == "Evaluate");
        target = &state.leaf;
        method = &definition(*target, "Linked.Leaf", "Evaluate");
        return 0;
    };
    interp::Options options;
    options.user = &probe;
    options.on_enter = [](void* user, const Method&, uint32_t) noexcept {
        ++static_cast<Probe*>(user)->entries;
    };
    options.select = [](void* user, const ir::Program&, uint32_t) -> interp::Entry {
        ++static_cast<Probe*>(user)->selections;
        return nullptr;
    };
    const auto exercise = [&](const Image& source, const Method& entry, bool linked, unsigned lookups,
                              unsigned frames, int32_t expected) {
        probe.lookups = probe.entries = probe.selections = 0;
        auto graph = ir::compile_linked(source, entry, linker);
        CHECK(probe.lookups == lookups && graph.linked == linked && graph.functions.size() == frames);
        CHECK(graph.owns_frame(0) && graph.functions.front().image == &source);
        if (frames == 2) {
            CHECK(graph.owns_frame(1) && graph.functions[1].image == &leaf);
            CHECK(graph.functions[1].method->token == entry.token);
        }
        const int32_t input = -5;
        const auto result = interp::execute(graph, &input, 1, options);
        CHECK(result.status == 0 && result.value == expected && probe.entries == frames);
        CHECK(probe.selections == (linked ? 0u : 1u));

        // Changing only the public bit must fail before any frame or backend
        // callback. Exercise the exact graph produced above, without relowering.
        graph.linked = !graph.linked;
        CHECK(!graph.owns_frame(0));
        probe.entries = probe.selections = 0;
        const auto rejected = interp::execute(graph, &input, 1, options);
        CHECK(rejected.status == 6 && rejected.steps == 0 && rejected.method == &entry);
        CHECK(!probe.entries && !probe.selections && probe.lookups == lookups);
    };
    // These are the same Release DLLs used by the .NET oracle below.
    exercise(leaf, definition(leaf, "Linked.Leaf", "Twice"), true, 0, 1, -10);
    linker.optional_resolver = true;
    exercise(leaf, definition(leaf, "Linked.Leaf", "Evaluate"), false, 0, 1, -15);
    exercise(leaf, definition(leaf, "Linked.Leaf", "Builtin"), false, 1, 1, 2);
    exercise(middle, definition(middle, "Linked.Middle", "Evaluate"), true, 1, 2, -8);
    linker.initializer = [](void*, const Image&, const Method&) -> const Method* { return nullptr; };
    exercise(middle, definition(middle, "Linked.Middle", "Twice"), true, 0, 1, -10);
}

void check_generic_scope(const std::vector<Bytes>& images, const novaclr::metadata::Image& bridge,
                         const novaclr::metadata::Image& target) {
    const auto& forward = definition(bridge, "Linked.MiddleGeneric", "ForwardTwo");
    const auto& single = definition(bridge, "Linked.MiddleGeneric", "Echo");
    const auto& rotate = definition(target, "Linked.LeafGeneric", "Rotate");
    CHECK(!rotate.locals_i32 && rotate.init_locals && rotate.local_count > 0);
    const novaclr::metadata::PeView pe(target.bytes);
    const novaclr::metadata::Tables tables(pe);
    const auto locals = tables.blob(tables.get(17, rotate.local_signature & 0xffffffu, 0));
    CHECK(locals.size >= 4 && target.bytes.at(locals.offset + 2) == 0x1e &&
          target.bytes.at(locals.offset + 3) == 1);
    const int32_t args[] = {7, 11};
    for (const bool local : {false, true}) {
        auto altered = images;
        if (local) {
            // Replace !!1 with int[]. A legal signature cannot be projected onto an i32 register.
            altered[2].at(locals.offset + 2) = 0x1d;
            altered[2].at(locals.offset + 3) = 8;
        } else {
            // The first call binds Echo<!!1> in a two-parameter method. Its
            // cache entry must not authorize !!1 in the next one-parameter method.
            CHECK(bridge.bytes.at(forward.il_offset + 1) == 0x28 && bridge.bytes.at(single.il_offset + 1) == 0x28);
            for (unsigned i = 2; i < 6; ++i) {
                altered[1].at(single.il_offset + i) = bridge.bytes.at(forward.il_offset + i);
            }
        }
        LoadContext context;
        const auto entry = context.resolve(context.load(altered, runtime), "Linked.GenericCaller");
        InvocationError error{};
        int32_t out = sentinel;
        CHECK(context.invoke_i32(entry, local ? "Rotate" : "PairCached", binary, args, 2, out, 300, 3, &error)
              == (local ? 5 : 3));
        CHECK(out == sentinel);
        if (local) {
            check_location(error, bridge.mvid, definition(bridge, "Linked.MiddleGeneric", "Rotate").token, 4);
        } else {
            check_location(error, bridge.mvid, single.token, 1);
        }
    }
}

TypeHandle check_generics(LoadContext& context, const std::string& path, bool alternate) {
    const std::vector<Bytes> images{read_dll(path + "/Root.dll"), read_dll(path + "/Middle.dll"),
                                    read_dll(path + "/Leaf.dll")};
    const auto root = context.load(images, runtime);
    const auto middle = context.dependency(root, reference(images[0], "Middle"));
    const auto entry = context.resolve(root, "Linked.GenericCaller");
    const auto open = context.resolve(middle, "Linked.MiddleGeneric");
    const auto source = novaclr::metadata::parse_image(images[0].data(), images[0].size());
    const auto bridge = novaclr::metadata::parse_image(images[1].data(), images[1].size());
    const auto target = novaclr::metadata::parse_image(images[2].data(), images[2].size());
    compare_multiple(context, entry, path, bridge, alternate);
    std::ifstream rows(path + "/generic.txt");
    std::string name, outcome;
    int32_t args[2], expected;
    unsigned count = 0, missing = 0, constrained = 0, overflows = 0;
    InvocationError error{};
    while (rows >> name && name != "initialized") {
        CHECK(rows >> args[0] >> args[1] >> outcome >> expected);
        const bool pair = name != "Echo" && name != "Constrained";
        int32_t value = sentinel;
        const auto status = context.invoke_i32(entry, name, pair ? binary : unary, args, pair ? 2 : 1,
                                                value, 100, 3, &error);
        const int32_t wanted = outcome == "ok" ? 0 : outcome == "overflow" ? 6 :
                               outcome == "missing" ? 4 : 5;
        if (status != wanted || value != (status ? sentinel : expected)) {
            std::fprintf(stderr, "generic %s(%d,%d) expected %s %d got %d %d %s %08X IL_%04X\n",
                         name.c_str(), args[0], args[1], outcome.c_str(), expected, status, value,
                         hex(error.mvid).c_str(), error.token, error.il_offset);
            std::exit(EXIT_FAILURE);
        }
        if (status == 6) {
            CHECK(name == "Sum");
            check_location(error, target.mvid, definition(target, "Linked.LeafGeneric", name).token, 2);
            ++overflows;
        } else if (status) {
            CHECK(alternate);
            check_location(error, bridge.mvid, definition(bridge, "Linked.MiddleGeneric", name).token, 1);
            if (status == 4) {
                CHECK(name == "Echo");
                ++missing;
            } else {
                CHECK(name == "Constrained" && outcome == "constraint");
                ++constrained;
            }
        }
        ++count;
    }
    CHECK(count == 65 && overflows == 2);
    CHECK(missing == (alternate ? 13u : 0u) && constrained == missing);
    int32_t x = 42, out = sentinel;
    CHECK(context.invoke_i32(open, "Echo", unary, &x, 1, out) != 0 && out == sentinel);
    for (const auto* blocked : {"InvalidLocal", "InvalidType"}) {
        CHECK(context.invoke_i32(entry, blocked, unary, &x, 1, out, 100, 3, &error) == 5);
        CHECK(out == sentinel);
        check_location(error, bridge.mvid, definition(bridge, "Linked.MiddleGeneric", blocked).token, 1);
    }
    for (const auto* blocked : {"Unsupported", "Mixed", "TooMany", "Nine", "Initialized"}) {
        CHECK(context.invoke_i32(entry, blocked, unary, &x, 1, out, 100, 3, &error) == 5);
        CHECK(out == sentinel);
        const auto& wrapper = definition(source, "Linked.GenericCaller", blocked);
        check_location(error, source.mvid, wrapper.token, wrapper.name == "Nine" ? 9 : 1);
    }
    int32_t warm;
    CHECK(name == "initialized" && rows >> expected >> warm);
    CHECK(!(rows >> name) && rows.eof());
    LoadContext initialized({}, VersionPolicy::Exact, InitializationPolicy::ExplicitI32);
    const auto active = initialized.resolve(initialized.load(images, runtime), "Linked.GenericCaller");
    int32_t input = 36;
    CHECK(initialized.invoke_i32(active, "Initialized", unary, &input, 1, out, 100, 4) == 0);
    CHECK(out == expected);
    input = -6;
    CHECK(initialized.invoke_i32(active, "Initialized", unary, &input, 1, out, 100, 3) == 0);
    CHECK(out == warm);
    if (alternate) return entry;

    check_optional_linker(bridge, target);
    check_generic_scope(images, bridge, target);
    const auto& echo = definition(source, "Linked.GenericCaller", "Echo");
    const auto& forward = definition(bridge, "Linked.MiddleGeneric", "Echo");
    try {
        (void)novaclr::ir::compile(source, echo);
        CHECK(false);
    } catch (const novaclr::ir::Error& blocked) {
        CHECK(blocked.status == 5 && blocked.token == echo.token && blocked.il_offset == 1 && !blocked.image);
    }
    out = sentinel;
    // Same x and y as the final Microsoft Recurse row. Seven swaps end at
    // the original second argument. Eleven frames include Middle and Leaf.
    const int32_t recursive[] = {7, 0};
    const auto& countdown = definition(source, "Linked.GenericCaller", "Countdown");
    CHECK(context.invoke_i32(entry, "Recurse", binary, recursive, 2, out, 300, 2, &error) == 7);
    CHECK(error.mvid == source.mvid && error.token == countdown.token && out == sentinel);
    CHECK(error.il_offset < countdown.il_size && source.bytes.at(countdown.il_offset + error.il_offset) == 0x28);
    CHECK(context.invoke_i32(entry, "Recurse", binary, recursive, 2, out, 300, 10, &error) == 7);
    check_location(error, bridge.mvid, definition(bridge, "Linked.MiddleGeneric", "Pick").token, 2);
    CHECK(out == sentinel);
    CHECK(context.invoke_i32(entry, "Recurse", binary, recursive, 2, out, 300, 11, &error) == 0 && out == 0);
    out = sentinel;
    CHECK(context.invoke_i32(entry, "Echo", unary, &x, 1, out, 8, 2, &error) == 7);
    check_location(error, bridge.mvid, forward.token, 1);
    CHECK(context.invoke_i32(entry, "Echo", unary, &x, 1, out, 7, 3, &error) == 7);
    check_location(error, source.mvid, echo.token, 6);
    CHECK(out == sentinel);
    CHECK(context.invoke_i32(entry, "Echo", unary, &x, 1, out, 8, 3) == 0 && out == x);
    // Replace the call operand only in the bytes passed to the native verifier.
    for (const bool malformed : {false, true}) {
        auto invalid = images;
        auto& bytes = invalid[malformed ? 0 : 1];
        const auto& caller = malformed ? echo : forward;
        const auto token = malformed ? 0x2b000000u : forward.token;
        CHECK(bytes.at(caller.il_offset + 1) == 0x28 && bytes.at(caller.il_offset + 5) == 0x2b);
        for (unsigned i = 0; i < 4; ++i) {
            bytes.at(caller.il_offset + 2 + i) = static_cast<uint8_t>(token >> (8 * i));
        }
        LoadContext rejected;
        const auto invalid_entry = rejected.resolve(rejected.load(invalid, runtime), "Linked.GenericCaller");
        out = sentinel;
        CHECK(rejected.invoke_i32(invalid_entry, "Echo", unary, &x, 1, out, 100, 3, &error)
              == (malformed ? 3 : 5));
        CHECK(out == sentinel);
        check_location(error, malformed ? source.mvid : bridge.mvid, caller.token, 1);
    }
    // The same MethodSpec row uses !!0 legally in Echo<T> and illegally in
    // Evaluate. Compile both sites together, visiting the closed caller first.
    auto mixed = images;
    const auto& pair = definition(source, "Linked.Root", "Combine");
    const auto& regular = definition(bridge, "Linked.Middle", "Evaluate");
    CHECK(mixed[0].at(pair.il_offset + 1) == 0x28 && mixed[0].at(pair.il_offset + 7) == 0x28);
    CHECK(mixed[1].at(regular.il_offset + 1) == 0x28);
    for (unsigned i = 2; i < 6; ++i) {
        mixed[0].at(pair.il_offset + i) = images[0].at(echo.il_offset + i);
        mixed[1].at(regular.il_offset + i) = images[1].at(forward.il_offset + i);
    }
    LoadContext rejected;
    const auto invalid_entry = rejected.resolve(rejected.load(mixed, runtime), "Linked.Root");
    CHECK(rejected.invoke_i32(invalid_entry, "Combine", binary, args, 2, out, 100, 3, &error) == 3);
    CHECK(out == sentinel);
    check_location(error, bridge.mvid, regular.token, 1);
    return entry;
}

void run(const std::string& original, const std::string& alternate) {
    LoadContext left, right;
    std::ifstream first(original + "/expected.txt"), second(alternate + "/expected.txt");
    const auto a = load(left, original, first);
    const auto b = load(right, alternate, second);
    CHECK(a.root_id == b.root_id && a.middle_id == b.middle_id && a.leaf_id != b.leaf_id);
    compare(left, a, first, false);
    compare(right, b, second, true);
    check_platform(left, a, original);
    check_platform(right, b, alternate);
    std::puts("NovaCLR linked platform: 26 Log2 calls and 26 pre-execution Abs rejections OK");
    check_limits(left, a);
    check_ownership(left, a, right, b);
    std::ifstream again(original + "/expected.txt");
    const auto fresh = load(left, original, again);
    int32_t x = 4, out = sentinel;
    CHECK(left.invoke_i32(a.root, "Evaluate", unary, &x, 1, out) == 2 && out == sentinel);
    CHECK(left.invoke_i32(fresh.root, "Evaluate", unary, &x, 1, out) == 0 && out == 16);
    CHECK(left.unload() == 0 && right.unload() == 0);
    check_initialization(original);
    check_fields(original);
    const auto caller = check_generics(left, original, false);
    check_generics(right, alternate, true);
    CHECK(left.invoke_i32(caller, "Echo", unary, &x, 1, out) == 0 && out == x);
    std::puts("NovaCLR linked MethodSpec: 65+65 rows, constraints, open calls, limits and isolation OK");
    std::puts("NovaCLR multiple generic arguments: 117+117 rows, local closures, arity and cache isolation OK");
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 4);
    try {
        run(argv[1], argv[2]);
        check_module(argv[1], false);
        check_module(argv[3], true);
    } catch (const novaclr::metadata::ParseError& error) {
        std::fprintf(stderr, "%d at %zu: %s\n", error.status, error.offset, error.reason);
        return 1;
    }
    std::puts("NovaCLR linked i32: 221+2 rows, MVID, budgets, depth and recovery OK");
}
