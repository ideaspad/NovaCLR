#include "vm/loading/load_context.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace {

using novaclr::metadata::ParseError;
using namespace novaclr::vm::loading;
using Bytes = std::vector<uint8_t>;
const std::vector<std::string> platform{
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"
};

Bytes image(const std::string& directory, const char* name) {
    std::ifstream stream(directory + "/" + name + ".dll", std::ios::binary);
    if (!stream) {
        throw std::runtime_error("missing nested type fixture");
    }
    return {std::istreambuf_iterator<char>(stream), {}};
}

void require(bool condition, const char* detail) {
    if (!condition) {
        throw std::runtime_error(detail);
    }
}

void reject(LoadContext& context, const std::vector<Bytes>& inputs,
            const std::vector<std::string>& grants = platform) {
    try {
        context.load(inputs, grants);
    } catch (const ParseError& error) {
        if (error.status == 4) {
            return;
        }
        throw;
    }
    throw std::runtime_error("published an incomplete or cyclic forwarder");
}

void check_platform_chain(const Bytes& facade, const Bytes& relay, const Bytes& good) {
    const std::vector<std::string> grants{
        "Impl, Version=1.2.3.4, Culture=neutral, PublicKeyToken=null, Flags=0"
    };
    const auto check_unavailable = [](const LoadContext& context, const AssemblyHandle& source) {
        for (const auto* name : {"Example.Outer", "Example.Outer+Inner"}) {
            try {
                context.resolve(source, name);
                throw std::runtime_error("platform leaf produced a local type");
            } catch (const ParseError& error) {
                if (error.status != 4) throw;
            }
        }
    };

    LoadContext local;
    reject(local, {facade, relay});
    reject(local, {facade, relay},
           {"Impl, Version=1.2.3.5, Culture=neutral, PublicKeyToken=null, Flags=0"});
    const auto root = local.load({facade, relay}, grants);
    const auto middle = local.dependency(root, 1);
    check_unavailable(local, middle);
    check_unavailable(local, root);

    LoadEvents events;
    events.resolving.emplace_back([&](const ResolutionRequest&) {
        return Resolution{ResolutionDecision::Share, {}, middle};
    });
    LoadContext consumer(std::move(events));
    reject(consumer, {facade});
    const auto shared = consumer.load({facade}, grants);
    require(local.unload() == 0, "platform provider unload failed");
    check_unavailable(consumer, shared);

    const auto restored = local.load({facade, relay, good}, platform);
    const auto destination = local.dependency(local.dependency(restored, 1), 1);
    const auto name = "Example.Outer+Inner";
    require(local.same_type(local.resolve(restored, name), local, local.resolve(destination, name)),
            "platform grant escaped its generation");
    check_unavailable(consumer, shared);
}

void run(const std::string& directory, const std::string& incomplete) {
    const auto facade = image(directory, "Facade");
    const auto relay = image(directory, "Relay");
    const auto bad = image(incomplete, "Impl");
    const auto good = image(directory, "Impl");
    check_platform_chain(facade, relay, good);

    LoadContext local;
    reject(local, {image(directory, "CycleA"), image(directory, "CycleB")});
    reject(local, {facade, relay, bad});
    const auto root = local.load({facade, relay, good}, platform);
    const auto destination = local.dependency(local.dependency(root, 1), 1);
    for (const auto* name : {"Example.Outer", "Example.Outer+Inner"}) {
        require(local.same_type(local.resolve(root, name), local, local.resolve(destination, name)),
                "local forwarding failed after rollback");
    }

    LoadContext provider;
    auto offer = provider.load({bad}, platform);
    const auto unrelated = provider.resolve(offer, "Example.Unrelated+Inner");
    const auto prior = provider.describe(provider.resolve(offer, "Example.Outer"));
    LoadEvents events;
    int notifications = 0;
    events.unloading.emplace_back([&] { ++notifications; });
    events.resolving.emplace_back([&](const ResolutionRequest&) {
        return Resolution{ResolutionDecision::Share, {}, offer};
    });
    LoadContext consumer(std::move(events));
    reject(consumer, {facade, relay});
    require(consumer.unload() == 0 && notifications == 0, "published a failed generation");
    require(provider.describe(unrelated).mvid == prior.mvid, "provider changed after rollback");
    require(provider.unload() == 0, "provider unload failed");

    offer = destination;
    const auto shared = consumer.load({facade, relay}, platform);
    const auto target = local.resolve(destination, "Example.Outer+Inner");
    const auto resolved = consumer.resolve(shared, "Example.Outer+Inner");
    require(consumer.same_type(resolved, local, target), "wrong target after rebind");
    const auto expected = local.describe(target);
    require(expected.assembly == prior.assembly && expected.mvid != prior.mvid, "wrong test identities");
    require(local.unload() == 0, "owner unload failed");
    require(consumer.describe(resolved).mvid == expected.mvid, "lost retained target");
    require(consumer.unload() == 0 && notifications == 1, "wrong unload count");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 3, "expected two fixture directories");
        run(argv[1], argv[2]);
        std::puts("NovaCLR nested forwarding: local, shared, rollback and unload passed");
        return 0;
    } catch (const ParseError& error) {
        std::fprintf(stderr, "status %d at %zu: %s\n", error.status, error.offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
