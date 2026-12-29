#include "vm/loading/load_context.h"

#include "metadata/pe.h"
#include "metadata/tables.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace novaclr::vm::loading;
using novaclr::metadata::ParseError;
using Bytes = std::vector<uint8_t>;
const std::vector<std::string> platform{
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"
};

void require(bool condition, const std::string& reason) {
    if (!condition) {
        throw std::runtime_error(reason);
    }
}

Bytes image(const std::string& directory, const std::string& name) {
    const auto file = directory + "/" + name + ".dll";
    std::ifstream input(file, std::ios::binary);
    require(input.good(), "missing " + file);
    return Bytes(std::istreambuf_iterator<char>{input}, {});
}

template<class Operation>
void reject(Operation operation, int32_t status) {
    try {
        operation();
    } catch (const ParseError& error) {
        if (error.status == status && error.reason[0]) {
            return;
        }
        throw;
    }
    throw std::runtime_error("expected status " + std::to_string(status));
}

std::string flag(bool value) {
    return value ? "True" : "False";
}

template<class Buffer>
std::string hex(const Buffer& bytes) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    for (const auto byte : bytes) {
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result;
}

// AssemblyName.FullName prints a null public key as a null token for an
// unsigned definition and omits zero flags. Match all other fields verbatim.
std::string full_name(std::string name) {
    const std::string flags = ", Flags=0";
    const std::string key = ", PublicKey=null";
    if (name.size() >= flags.size() && name.compare(name.size() - flags.size(), flags.size(), flags) == 0) {
        name.resize(name.size() - flags.size());
    }
    if (name.size() >= key.size() && name.compare(name.size() - key.size(), key.size(), key) == 0) {
        name.replace(name.size() - key.size(), key.size(), ", PublicKeyToken=null");
    }
    return name;
}

std::string invoke(const LoadContext& context, const TypeHandle& type, const char* method, int32_t value) {
    int32_t result = 0;
    InvocationError error{};
    const auto status = context.invoke_i32(type, method, "i32(i32)", &value, 1, result, 1000, 16, &error);
    if (status != 0) {
        std::fprintf(stderr, "%s: status %d, token %08x, IL_%04x\n", method, status, error.token, error.il_offset);
        throw std::runtime_error("unexpected invocation failure");
    }
    return std::to_string(result);
}

struct Trace {
    std::vector<std::string> lines;

    LoadEvents borrow(const AssemblyHandle& offer, uint32_t* reference = nullptr) {
        LoadEvents events;
        events.resolving.emplace_back([this](const ResolutionRequest& request) {
            lines.push_back("first " + full_name(request.assembly));
            return Resolution{};
        });
        events.resolving.emplace_back([this, &offer, reference](const ResolutionRequest& request) {
            lines.push_back("share " + full_name(request.assembly));
            if (reference) {
                *reference = request.reference_rid;
            }
            return Resolution{ResolutionDecision::Share, {}, offer};
        });
        events.resolving.emplace_back([this](const ResolutionRequest&) {
            lines.push_back("unexpected extra handler");
            return Resolution{};
        });
        return events;
    }

    void record(const std::string& name, const LoadContext& context, const TypeHandle& type) {
        const auto location = context.describe(type);
        lines.push_back(name + " " + full_name(location.assembly) + " " + hex(location.mvid) + " " +
                        std::to_string(location.type_rid));
    }

    void compare(const std::string& path) const {
        std::ifstream oracle(path);
        require(oracle.good(), "missing " + path);
        std::string expected;
        for (size_t i = 0; i < lines.size(); ++i) {
            require(static_cast<bool>(std::getline(oracle, expected)), "truncated " + path);
            if (expected != lines[i]) {
                std::fprintf(stderr, "line %zu\n.NET    %s\nNovaCLR %s\n", i + 1, expected.c_str(), lines[i].c_str());
                throw std::runtime_error("shared dependency mismatch");
            }
        }
        require(!std::getline(oracle, expected) && oracle.eof(), "extra or unreadable reference rows");
        std::printf("NovaCLR: %zu shared dependency observations match .NET\n", lines.size());
    }
};

void test_forwarders(Trace& trace, const std::string& assemblies, const std::string& alternative) {
    const auto relay = image(assemblies, "Relay");
    const auto facade = image(assemblies, "Facade");
    const auto implementation = image(alternative, "Impl");
    LoadContext owner;
    LoadContext other;
    LoadContext copy;
    const auto left = owner.load({relay, implementation}, platform);
    const auto right = other.load({relay, image(assemblies, "Impl")}, platform);
    const auto first_impl = owner.dependency(left, 1);
    const auto second_impl = other.dependency(right, 1);
    const auto duplicate = copy.load({implementation}, platform);
    // Borrowing the forwarder must not implicitly authorize the platform
    // references of its implementation or relax strong identity checks.
    Trace rejected;
    LoadContext missing_platform(rejected.borrow(left));
    reject([&] { missing_platform.load({facade}, {}); }, 4);
    LoadContext wrong_identity(rejected.borrow(first_impl), VersionPolicy::ResolverCompatible);
    for (const auto* wrong : {"WrongCulture", "WrongKey"}) {
        reject([&] { wrong_identity.load({image(assemblies, wrong)}, platform); }, 4);
    }
    require(rejected.lines.size() == 6, "missing platform or identity callback");
    LoadContext imported(trace.borrow(left));
    LoadContext separate(trace.borrow(right));
    const auto first_facade = imported.load({facade}, platform);
    const auto second_facade = separate.load({facade}, platform);
    for (const auto* name : {"Example.Outer", "Example.Outer+Inner"}) {
        const auto first = imported.resolve(first_facade, name);
        const auto second = separate.resolve(second_facade, name);
        trace.record(name, imported, first);
        trace.record(name, separate, second);
        trace.lines.push_back("same " + flag(imported.same_type(first, owner, owner.resolve(first_impl, name))) +
                              " " + flag(separate.same_type(second, other, other.resolve(second_impl, name))) +
                              " " + flag(imported.same_type(first, separate, second)) +
                              " " + flag(imported.same_type(first, copy, copy.resolve(duplicate, name))));
        const auto local = imported.dependency(imported.dependency(first_facade, 1), 1);
        require(imported.same_type(first, imported, imported.resolve(local, name)), "nested dependency identity");
        reject([&] { imported.resolve(first_impl, name); }, 2);
    }
    const auto type = imported.resolve(first_facade, "Example.Outer");
    trace.lines.push_back("apply " + invoke(imported, type, "Apply", 7));
    require(owner.unload() == 0, "owner unload");
    trace.lines.push_back("retained " + invoke(imported, imported.resolve(first_facade, "Example.Outer"),
                                                "Apply", -11));
    require(imported.unload() == 0 && separate.unload() == 0 && other.unload() == 0 && copy.unload() == 0,
            "forwarder unload");
    reject([&] { imported.describe(type); }, 2);
}

void test_versions(Trace& trace, const std::string& resources) {
    for (bool higher : {true, false}) {
        trace.lines.push_back(higher ? "higher" : "lower");
        const auto peer = image(resources, higher ? "forward/LoopB" : "low-major/LoopB");
        const auto facade = image(resources, higher ? "forward/LoopFacade" : "high/LoopFacade");
        LoadContext provider({}, VersionPolicy::AllowHigherLoaded);
        const auto shared = provider.load({peer, image(resources, "LoopA")}, platform);
        const auto original = provider.resolve(shared, "Cycle.LoopB");
        // First resolutions are exact in both non-compatible modes. These
        // internal assertions are separate from the CLR observation rows.
        for (auto policy : {VersionPolicy::Exact, VersionPolicy::AllowHigherLoaded}) {
            Trace rejected;
            LoadContext strict(rejected.borrow(shared), policy);
            reject([&] { strict.load({facade}, platform); }, 4);
            require(rejected.lines.size() == 2, "wrong-version handler count");
            require(strict.unload() == 0, "rejected generation unload");
        }
        LoadContext consumer(trace.borrow(shared), VersionPolicy::ResolverCompatible);
        const auto forwarding = consumer.load({facade}, platform);
        const auto type = consumer.resolve(forwarding, "Cycle.LoopB");
        trace.record("Cycle.LoopB", consumer, type);
        trace.lines.push_back("forward " + flag(consumer.same_type(type, provider, original)) + " " +
                              invoke(consumer, type, "Run", 13));
        require(consumer.unload() == 0 && provider.unload() == 0, "version unload");
    }
}

void test_cycle(Trace& trace, const std::string& resources, const std::string& caller) {
    LoadEvents notifications;
    notifications.unloading.emplace_back([&] { trace.lines.push_back("provider unloading"); });
    LoadContext cycle(std::move(notifications));
    const auto peer_b = cycle.load({image(resources, "LoopB"), image(resources, "LoopA")}, platform);
    const auto peer_a = cycle.dependency(peer_b, 2);
    const auto source = cycle.resolve(peer_a, "Cycle.LoopA");
    const auto owner = cycle.resolve(peer_b, "Cycle.LoopB");
    const auto input = image(caller, "LoopA");
    auto offer = peer_a;
    uint32_t reference = 0;
    LoadEvents handlers = trace.borrow(offer, &reference);
    handlers.unloading.emplace_back([&] { trace.lines.push_back("consumer unloading"); });
    LoadContext client(std::move(handlers));
    // A wrong-name bind fails eagerly and must not publish a generation.
    reject([&] { client.load({input}, platform); }, 4);
    trace.lines.push_back("FileLoadException");
    require(client.unload() == 0, "failed generation cleanup");
    offer = peer_b;
    reference = 0;
    const auto root = client.load({input}, platform);
    const auto local = client.resolve(root, "Cycle.LoopA");
    trace.lines.push_back("run " + invoke(client, local, "Run", 3));
    const auto bound_module = client.dependency(root, reference);
    const auto back_module = client.dependency(bound_module, 2);
    const auto bound = client.resolve(bound_module, "Cycle.LoopB");
    const auto back = client.resolve(back_module, "Cycle.LoopA");
    trace.record("Cycle.LoopA", client, local);
    trace.record("Cycle.LoopB", client, bound);
    trace.record("Cycle.LoopA", client, back);
    trace.lines.push_back("closed " + flag(client.same_type(local, cycle, source)) + " " +
                          flag(client.same_type(back, cycle, source)) + " " +
                          flag(client.same_type(bound, cycle, owner)));
    trace.lines.push_back("bump " + invoke(client, local, "Bump", 3) + " " + invoke(cycle, source, "Bump", 3));
    require(cycle.unload() == 0, "cycle unload");
    reject([&] { cycle.describe(source); }, 2);
    trace.lines.push_back("retained " + invoke(client, local, "Run", -4) + " " +
                          invoke(client, local, "Run", INT32_MAX));
    trace.lines.push_back("resource LoopB " + hex(client.resource(bound_module, "Text")));
    trace.lines.push_back("resource LoopA " + hex(client.resource(back_module, "Text")));
    require(client.unload() == 0, "client unload");
    reject([&] { client.describe(back); }, 2);
}

// Resolve the RID from each actual input. A shared forwarder has a different
// AssemblyRef table from the implementation containing the target MethodDef.
uint32_t reference(const Bytes& bytes, const std::string& name) {
    const novaclr::metadata::PeView pe(bytes);
    const novaclr::metadata::Tables tables(pe);
    uint32_t match = 0;
    for (uint32_t rid = 1; rid <= tables.count(35); ++rid) {
        if (tables.string(tables.get(35, rid, 6)) == name) {
            require(!match, "ambiguous reference to " + name);
            match = rid;
        }
    }
    require(match != 0, "missing reference to " + name);
    return match;
}

void test_generics(const std::string& directory) {
    const auto input = [&](const std::string& project, const std::string& assembly) {
        return image(directory + "/" + project + "/bin/Release/net10.0", assembly);
    };
    const auto root = input("Root", "Root");
    const auto leaf = input("Leaf", "Leaf");
    constexpr auto allow = InitializationPolicy::ExplicitI32;
    Trace trace;
    for (const std::string scenario : {"Higher", "Facade", "Wrong"}) {
        const bool forwarded = scenario != "Higher";
        const bool wrong = scenario == "Wrong";
        const auto middle = input(forwarded ? "Facade" : "Higher", "Middle");
        const auto implementation = forwarded ? input("Impl", "MiddleImpl") : middle;
        std::vector<Bytes> modules{middle};
        if (forwarded) {
            modules.push_back(implementation);
        }
        modules.push_back(wrong ? input("Wrong", "Leaf") : leaf);
        LoadContext owner({}, VersionPolicy::Exact, allow);
        const auto offered = owner.load(modules, platform);
        const auto definition = owner.resolve(offered, "Linked.MiddleGeneric");
        const std::vector<Bytes> client_images{root, leaf};
        for (const auto policy : {VersionPolicy::Exact, VersionPolicy::AllowHigherLoaded}) {
            Trace rejected;
            LoadContext strict(rejected.borrow(offered), policy, allow);
            reject([&] { strict.load(client_images, platform); }, 4);
            require(rejected.lines.size() == 2, "shared MethodSpec strict binding");
        }
        Trace events;
        uint32_t request = 0;
        LoadContext borrower(events.borrow(offered, &request), VersionPolicy::ResolverCompatible, allow);
        const auto caller = borrower.load(client_images, platform);
        require(request == reference(root, "Middle"), "wrong shared request");
        const auto facade = borrower.dependency(caller, request);
        const auto bound = forwarded ? borrower.dependency(facade, reference(middle, "MiddleImpl")) : facade;
        const auto target = borrower.resolve(bound, "Linked.MiddleGeneric");
        const auto remote = borrower.resolve(borrower.dependency(bound, reference(implementation, "Leaf")),
                                             "Linked.LeafGeneric");
        const auto local = borrower.resolve(borrower.dependency(caller, reference(root, "Leaf")),
                                            "Linked.LeafGeneric");
        require(borrower.same_type(target, owner, definition), "wrong generic provider");
        require(!borrower.same_type(remote, borrower, local), "merged two Leaf definitions");
        trace.record(scenario, borrower, target);
        trace.record("remote", borrower, remote);
        trace.record("local", borrower, local);
        const auto entry = borrower.resolve(caller, "GenericCaller");
        for (const bool retained : {false, true}) {
            if (retained) {
                require(owner.unload() == 0, "generic unload");
                reject([&] { owner.describe(definition); }, 2);
            }
            for (const int32_t x : {17, -3, 0, INT32_MIN, INT32_MAX}) {
                for (const std::string name : {"Echo", "Constrained", "Sum", "Rotate", "Last", "Local"}) {
                    InvocationError error{};
                    constexpr int32_t sentinel = -923456;
                    int32_t value = sentinel;
                    const auto status = borrower.invoke_i32(entry, name, "i32(i32)", &x, 1, value,
                                                            1000, 8, &error);
                    const int expected = wrong && name == "Echo" ? 4 : wrong && name == "Constrained" ? 5 :
                                         name == "Sum" && x == INT32_MAX ? 6 : 0;
                    const auto label = scenario + " " + name + " " + std::to_string(x);
                    require(status == expected, label + " status " + std::to_string(status));
                    std::string result;
                    if (status) {
                        const auto origin = borrower.describe(status == 6 ? remote : target);
                        require(value == sentinel && error.mvid == origin.mvid && !error.cached,
                                label + " failure location");
                        result = status == 4 ? "missing" : status == 5 ? "constraint" : "overflow";
                        result += " " + std::to_string(error.token) + " " + std::to_string(error.il_offset);
                    } else {
                        result = std::to_string(value);
                    }
                    trace.lines.push_back(name + " " + std::to_string(x) + " " + result);
                }
            }
            require(events.lines.size() == 2, "unexpected additional generic resolution");
        }
        require(borrower.unload() == 0, "generic borrower unload");
        reject([&] { borrower.describe(target); }, 2);
    }
    trace.compare(directory + "/generic.txt");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 3 && std::string(argv[1]) == "--generics") {
            test_generics(argv[2]);
            return 0;
        }
        require(argc == 6, "expected assembly, alternative, resources, caller and oracle paths");
        Trace trace;
        test_forwarders(trace, argv[1], argv[2]);
        test_versions(trace, argv[3]);
        test_cycle(trace, argv[3], argv[4]);
        trace.compare(argv[5]);
        return 0;
    } catch (const ParseError& error) {
        std::fprintf(stderr, "status %d at %zu: %s\n", error.status, error.offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
