#include "metadata/assembly_refs.h"
#ifndef NOVACLR_CONTEXT_ONLY
#include "novaclr.h"
#endif
#include "vm/loading/load_context.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
namespace md = novaclr::metadata;
using namespace novaclr::vm::loading;
using Bytes = std::vector<uint8_t>;
const std::vector<std::string> platform{
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"
};
constexpr char inner[] = "Example.Outer+Node+Inner";
constexpr int sentinel = -987654321;

void require(bool valid, const std::string& message) {
    if (!valid) throw std::runtime_error(message);
}

template<class F>
void reject(int status, F attempt, const char* message) {
    try {
        attempt();
    } catch (const md::ParseError& error) {
        if (status == error.status) return;
        throw;
    }
    throw std::runtime_error(message);
}

struct Inputs {
    std::string dir;

    Bytes operator()(const std::string& name) const {
        std::ifstream file(dir + "/" + name + ".dll", std::ios::binary);
        require(file.good(), "missing fixture " + name);
        return {std::istreambuf_iterator<char>(file), {}};
    }
};

struct Row {
    std::string label, client, facade, relay, leaf, mvid;
    uint32_t member, type, target, root, site;
    int32_t input, expected, control;
};
using Group = std::vector<Row>;

std::map<std::string, Group> read_rows(const Inputs& inputs) {
    std::ifstream file(inputs.dir + "/expected.txt");
    std::map<std::string, Group> groups;
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream stream(line);
        Row row{};
        stream >> row.label >> row.client >> row.facade >> row.relay >> row.leaf >> std::hex
               >> row.member >> row.type >> row.target >> row.mvid >> row.root >> std::dec
               >> row.site >> row.input >> row.expected >> row.control;
        require(!stream.fail() && row.mvid.size() == 32, "invalid reference row");
        groups[row.label].push_back(row);
    }
    require(groups.size() == 5, "wrong number of groups");
    for (const auto& group : groups) require(group.second.size() == 5, "wrong number of inputs");
    return groups;
}

std::string id(const std::array<uint8_t, 16>& bytes) {
    const char hex[] = "0123456789ABCDEF";
    std::string value;
    for (const auto byte : bytes) {
        value += hex[byte >> 4];
        value += hex[byte & 15];
    }
    return value;
}

uint32_t reference(const Bytes& data, std::string_view assembly) {
    md::PeView pe(data);
    md::Tables tables(pe);
    for (uint32_t row = 1; row <= tables.count(35); ++row) {
        if (tables.string(tables.get(35, row, 6)) == assembly) return row;
    }
    throw std::runtime_error("fixture has no AssemblyRef");
}

std::vector<Bytes> images(const Inputs& data, const Row& info) {
    return {data(info.client), data(info.facade), data(info.relay), data(info.leaf)};
}

void runtime_exports(const Inputs& data) {
    std::ifstream expected(data.dir + "/bcl.txt");
    Inputs runtime;
    require(bool(std::getline(expected, runtime.dir)), "missing .NET nested export list");
    md::AssemblyCatalog catalog;
    const auto facade = runtime("System.Runtime");
    const md::PeView pe(facade);
    const md::Tables tables(pe);
    catalog.add(pe, tables);
    const auto source = md::token_identity(pe, tables);
    std::map<std::string, std::pair<size_t, std::string>> targets;
    std::string type, assembly, mvid;
    uint32_t token = 0, count = 0;
    while (expected >> type >> assembly >> std::hex >> token >> mvid) {
        if (!targets.count(assembly)) {
            const auto image = runtime(assembly);
            const md::PeView target(image);
            const md::Tables rows(target);
            const auto guid = rows.guid(rows.get(0, 1, 2));
            std::array<uint8_t, 16> bytes{};
            require(guid.size == bytes.size(), "invalid .NET module identity");
            std::copy_n(image.data() + guid.offset, guid.size, bytes.begin());
            targets.emplace(assembly, std::make_pair(catalog.add(target, rows), id(bytes)));
        }
        const auto& definition = targets.at(assembly);
        const auto resolved = catalog.resolve(source, type);
        require(resolved.module == definition.first && definition.second == mvid &&
                (resolved.type_rid | 0x02000000u) == token, "wrong .NET definition " + type);
        ++count;
    }
    require(expected.eof() && count == 38, "wrong .NET export count");
}

struct Trace {
    std::array<uint32_t, 4> tokens{}, depths{};
    size_t count = 0;

    static void record(void* user, uint32_t token, uint32_t depth) noexcept {
        auto& trace = *static_cast<Trace*>(user);
        if (trace.count < trace.tokens.size()) {
            trace.tokens[trace.count] = token;
            trace.depths[trace.count] = depth;
        }
        ++trace.count;
    }
};

void check_call(LoadContext& context, const TypeHandle& entry, const Row& row, Trace& trace) {
    InvocationError error{};
    int32_t result = sentinel;
    trace = {};
    auto status = context.invoke_i32(entry, "Run", "i32(i32)", &row.input, 1, result, 1000000, 64, &error);
    require(status == 0 && result == row.expected, "Run status=" + std::to_string(status) +
        " result=" + std::to_string(result) + " site=" + std::to_string(error.il_offset));
    require(trace.count == 2 && trace.tokens[0] == row.root && trace.tokens[1] == row.target &&
            trace.depths[0] + 1 == trace.depths[1], "missing root or target entry");
}

void context_calls(const Inputs& data, const Group& rows) {
    const Row& info = rows.front();
    const auto modules = images(data, info);
    const bool higher = info.label.find("Higher") == 0;
    if (higher) {
        LoadContext exact;
        reject(4, [&] { exact.load(modules, platform); }, "rolled forward in exact mode");
    }
    Trace trace;
    LoadEvents events;
    events.observer = &trace;
    events.on_enter = Trace::record;
    LoadContext context(std::move(events), higher ? VersionPolicy::AllowHigherLoaded : VersionPolicy::Exact);
    const auto root = context.load(modules, platform);
    const auto source = context.dependency(root, reference(modules[0], "Facade"));
    const auto hop = context.dependency(source, reference(modules[1], "Relay"));
    const auto destination = context.dependency(hop, reference(modules[2], "Leaf"));
    const auto selected = context.resolve(source, inner);
    require(context.same_type(selected, context, context.resolve(hop, inner)) &&
            context.same_type(selected, context, context.resolve(destination, inner)), "wrong forwarder target");
    const auto type = context.describe(selected);
    const auto member = context.describe_member(root, info.member);
    require(id(type.mvid) == info.mvid && (type.type_rid | 0x02000000u) == info.type &&
            member.type.mvid == type.mvid && member.type.type_rid == type.type_rid &&
            member.type.assembly == type.assembly && member.token == info.target &&
            member.signature == Bytes{0, 1, 8, 8}, "wrong module, owner, overload or definition");
    const auto entry = context.resolve(root, "Client.Entry");
    for (const Row& row : rows) {
        int32_t result = sentinel;
        require(context.invoke_i32(entry, "Direct", "i32(i32)", &row.input, 1, result) == 0 &&
                result == row.control, "top-level control");
        check_call(context, entry, row, trace);
        require(context.invoke_i32(selected, "Project", "i32(i32)", &row.input, 1, result) == 0 &&
                result == (row.expected ^ 127), "nested entry");
    }
    int32_t result = sentinel;
    require(context.invoke_i32(entry, "Run", "i32(i32)", &info.input, 1, result, 0) == 7 &&
            result == sentinel, "budget or result publication");
    require(context.unload() == 0, "unload failed");
    reject(2, [&] { context.describe(selected); }, "stale type");
    require(context.invoke_i32(entry, "Run", "i32(i32)", &info.input, 1, result) == 2 &&
            result == sentinel, "stale invocation");
}


void unavailable(LoadContext& context, const AssemblyHandle& root, const Row& row, int32_t expected,
                 const std::string& label) {
    const auto entry = context.resolve(root, "Client.Entry");
    InvocationError error{};
    int32_t result = sentinel;
    const auto status = context.invoke_i32(entry, "Run", "i32(i32)", &row.input, 1,
                                            result, 1000000, 64, &error);
    require(status == expected && result == sentinel && error.token == row.root &&
            error.il_offset == row.site, label + " status=" + std::to_string(status) +
            " offset=" + std::to_string(error.il_offset));
}

void inaccessible(const Inputs& data, const Row& row, const std::string& name) {
    auto modules = images(data, row);
    modules[3] = data(name);
    Trace trace;
    LoadEvents events;
    events.observer = &trace;
    events.on_enter = Trace::record;
    LoadContext context(std::move(events));
    const auto root = context.load(modules, platform);
    // Locating the metadata declaration does not authorize a call.
    const auto declaration = context.describe_member(root, row.member);
    const auto actual = md::parse_image(modules[3].data(), modules[3].size());
    const auto& method = actual.methods.at((declaration.token & 0xffffffu) - 1);
    require(declaration.type.mvid == actual.mvid && id(actual.mvid) != row.mvid && method.type == inner &&
            method.name == "Project" && method.signature == "i32(i32)", "wrong replacement");
    unavailable(context, root, row, 5, name);
    int32_t result = sentinel;
    const auto type = context.resolve(context.dependency(root, reference(modules[0], "Facade")), inner);
    require(context.invoke_i32(type, "Project", "i32(i32)", &row.input, 1, result) == 5 &&
            result == sentinel && trace.count == 0, "inaccessible entry or executed body");
}

void invalid_chains(const Inputs& data, const Row& row) {
    auto modules = images(data, row);
    LoadContext context;
    modules[3] = data("Cycle");
    reject(4, [&] { context.load(modules, platform); }, "forwarder cycle");
    modules[3] = data("Missing");
    reject(4, [&] { context.load(modules, platform); }, "same name on a different parent");
    modules[3] = data("LeafV2");
    modules[2] = data("ThinRelayV2");
    reject(4, [&] { context.load(modules, platform); }, "missing relay export");
    modules[1] = data("ThinFacadeV2");
    for (const auto* relay : {"ThinRelayV2", "RelayV2"}) {
        modules[2] = data(relay);
        const auto root = context.load(modules, platform);
        reject(4, [&] { context.describe_member(root, row.member); }, "used an outer-only export");
        unavailable(context, root, row, 4, relay);
        require(context.unload() == 0, "unload outer-only graph");
    }
    LoadContext higher({}, VersionPolicy::AllowHigherLoaded);
    reject(4, [&] {
        higher.load({data("ClientV10"), data("FacadeV10"), data("RelayV10"), data("LeafV2")}, platform);
    }, "accepted lower target version");
    const auto good = images(data, row);
    const auto root = context.load(good, platform);
    require(context.describe_member(root, row.member).token == row.target, "rollback");
}

void malformed_reference(const Inputs& data, const Row& row, bool cycle) {
    auto modules = images(data, row);
    auto& caller = modules.front();
    {
        const md::PeView pe(caller);
        const md::Tables table(pe);
        const auto child = table.get(10, row.member & 0xffffffu, 0) >> 3;
        const auto parent = table.get(1, child, 0) >> 2;
        const auto outer = table.get(1, parent, 0) >> 2;
        const auto value = cycle ? (child << 2) | 3u : table.get(1, outer, 2);
        const auto at = table.offset(1, child, cycle ? 0 : 2);
        require(value && value <= 0xffffu && at + 1 < caller.size(), "bad TypeRef fixture");
        caller[at] = static_cast<uint8_t>(value);
        caller[at + 1] = static_cast<uint8_t>(value >> 8);
    }
    LoadContext context;
    const auto root = context.load(modules, platform);
    const auto status = cycle ? 3 : 5;
    reject(status, [&] { context.describe_member(root, row.member); }, "malformed TypeRef resolved");
    unavailable(context, root, row, status, "invalid child TypeRef");
}

void shared_calls(const Inputs& data, const Row& row) {
    const auto modules = images(data, row);
    LoadContext owner;
    const auto offer = owner.load({modules[1], modules[2], modules[3]}, platform);
    const auto type = owner.resolve(offer, inner);
    Trace trace;
    LoadEvents events;
    events.observer = &trace;
    events.on_enter = Trace::record;
    events.resolving.emplace_back([&](const ResolutionRequest&) {
        return Resolution{ResolutionDecision::Share, {}, offer};
    });
    LoadContext consumer(std::move(events));
    const auto root = consumer.load({modules[0]}, platform);
    const auto forwarded = consumer.resolve(consumer.dependency(root, reference(modules[0], "Facade")), inner);
    require(consumer.same_type(forwarded, owner, type), "rebound shared definition");
    const auto entry = consumer.resolve(root, "Client.Entry");
    check_call(consumer, entry, row, trace);
    require(owner.unload() == 0, "owner unload");
    reject(2, [&] { owner.describe(type); }, "live old definition");
    check_call(consumer, entry, row, trace);
    require(consumer.unload() == 0, "consumer unload");
    reject(2, [&] { consumer.describe(forwarded); }, "live retained type after consumer unload");
}

#ifndef NOVACLR_CONTEXT_ONLY
struct Host {
    uint64_t context = 0;
    Host() { require(novaclr_create(NOVACLR_ABI_V1, &context) == 0, "host create"); }
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;
    ~Host() { novaclr_destroy(context); }

    uint64_t load(const Bytes& bytes) const {
        uint64_t handle = 0;
        require(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &handle) == 0,
                "host load");
        return handle;
    }

    uint64_t resolve(uint64_t assembly, const char* method) const {
        uint64_t handle = 0;
        const auto status = novaclr_resolve(context, assembly, "Client.Entry", method, "i32(i32)", &handle);
        require(status == 0, "host resolve " + std::to_string(status));
        return handle;
    }

    void check(uint64_t assembly, const Group& rows) const {
        const auto control = resolve(assembly, "Direct");
        const auto method = resolve(assembly, "Run");
        std::vector<int32_t> inputs, expected;
        for (const auto& row : rows) {
            int32_t result = sentinel;
            require(novaclr_invoke_i32(context, control, &row.input, 1, &result) == 0 &&
                    result == row.control, "host top-level control");
            const auto status = novaclr_invoke_i32(context, method, &row.input, 1, &result);
            require(status == 0 && result == row.expected, "host invoke " + std::to_string(status));
            inputs.push_back(row.input);
            expected.push_back(row.expected);
        }
        require(novaclr_invoke_i32_batch(context, method, inputs.data(), 1,
                    static_cast<uint32_t>(inputs.size()), inputs.data()) == 0 && inputs == expected, "host batch");
    }
};

void array_calls(const Inputs& data, const Group& rows) {
    Host host;
    const auto modules = images(data, rows.front());
    const auto client = host.load(modules[0]);
    host.load(modules[1]);
    host.load(modules[2]);
    host.load(modules[3]);
    const auto control = host.resolve(client, "ArrayControl");
    const auto method = host.resolve(client, "ViaArray");
    for (const Row& row : rows) {
        int32_t result = sentinel;
        require(novaclr_invoke_i32(host.context, control, &row.input, 1, &result) == 0 &&
                result == row.control, "typed control");
        const auto status = novaclr_invoke_i32(host.context, method, &row.input, 1, &result);
        require(status == 0 && result == row.expected, "typed invoke " + std::to_string(status));
    }
}

void host_calls(const Inputs& data, const Group& first, const Group& second) {
    Host host;
    std::array<uint64_t, 2> clients{};
    size_t slot = 0;
    for (const auto* group : {&first, &second}) {
        const auto& info = group->front();
        clients[slot++] = host.load(data(info.client));
        host.load(data(info.facade));
        host.load(data(info.relay));
        host.load(data(info.leaf));
    }
    host.check(clients[1], second);
    host.check(clients[0], first);
    host.check(clients[1], second);
}

void host_reject(const Host& host, uint64_t client, const Row& row) {
    for (const char* name : {"Run", "ViaArray"}) {
        const auto method = host.resolve(client, name);
        int32_t result = sentinel;
        const auto status = novaclr_invoke_i32(host.context, method, &row.input, 1, &result);
        require(status == 5 && result == sentinel, std::string(name) + " reject status=" + std::to_string(status));
        const int32_t inputs[]{row.input, 42};
        std::array<int32_t, 2> batch{sentinel, sentinel};
        require(novaclr_invoke_i32_batch(host.context, method, inputs, 1, 2, batch.data()) == 5 &&
                batch[0] == sentinel && batch[1] == sentinel, "host published rejected batch");
    }
}

void host_negative(const Inputs& data, const Row& row, const std::string& name) {
    auto modules = images(data, row);
    if (name == "ThinFacadeV2") modules[1] = data(name);
    else if (name == "ThinRelayV2") modules[2] = data(name);
    else modules[3] = data(name);
    Host host;
    const auto client = host.load(modules[0]);
    host.load(modules[1]);
    host.load(modules[2]);
    host.load(modules[3]);
    host_reject(host, client, row);
}

void host_retry(const Inputs& data, const Group& rows) {
    Host host;
    const auto modules = images(data, rows.front());
    const auto client = host.load(modules[0]);
    host.load(modules[1]);
    host.load(modules[2]);
    host.load(data("LeafV10"));
    host_reject(host, client, rows.front());
    host.load(modules[3]);
    host.check(client, rows);
    host.load(data("HiddenOuter"));
    host_reject(host, client, rows.front());
}

#endif

int failures = 0;
template<class F>
void verify(const std::string& label, F test) {
    try {
        test();
        if (!label.empty()) std::cout << "PASS " << label << '\n';
        return;
    } catch (const md::ParseError& error) {
        std::cerr << "FAIL " << label << " status=" << error.status << " offset=" << error.offset
                  << " " << error.reason << '\n';
    } catch (const std::exception& error) {
        std::cerr << "FAIL " << label << " " << error.what() << '\n';
    }
    ++failures;
}

void run(const Inputs& inputs) {
    verify("System.Runtime 38 nested exports", [&] { runtime_exports(inputs); });
    const auto groups = read_rows(inputs);
    for (const auto& pair : groups)
        verify("LoadContext " + pair.first, [&] { context_calls(inputs, pair.second); });
    const auto& low = groups.at("Complete");
    verify("missing, sparse, cycle", [&] { invalid_chains(inputs, low.front()); });
    verify("recursive TypeRef", [&] { malformed_reference(inputs, low.front(), true); });
    verify("qualified child TypeRef", [&] { malformed_reference(inputs, low.front(), false); });
    verify("shared lifetime", [&] { shared_calls(inputs, low.front()); });
    for (const char* leaf : {"HiddenOuter", "HiddenMiddle", "HiddenInner", "HiddenMethod", "Initialized"})
        verify(std::string("context reject ") + leaf, [&] { inaccessible(inputs, low.front(), leaf); });
#ifndef NOVACLR_CONTEXT_ONLY
    const auto& high = groups.at("ExactHigh");
    verify("ABI 2+10", [&] { host_calls(inputs, low, high); });
    verify("ABI 10+2", [&] { host_calls(inputs, high, low); });
    verify("ABI array v2", [&] { array_calls(inputs, low); });
    verify("ABI array v10", [&] { array_calls(inputs, high); });
    verify("ABI reject lower target", [&] { host_negative(inputs, high.front(), "LeafV2"); });
    verify("ABI exact retry", [&] { host_retry(inputs, low); });
    for (const char* file : {"HiddenOuter", "HiddenMiddle", "HiddenInner", "HiddenMethod", "Initialized",
                             "Missing", "Cycle", "ThinRelayV2", "ThinFacadeV2"})
        verify(std::string("ABI reject ") + file, [&] { host_negative(inputs, low.front(), file); });
#endif
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    verify({}, [&] { run({argv[1]}); });
    return failures ? 1 : 0;
}
