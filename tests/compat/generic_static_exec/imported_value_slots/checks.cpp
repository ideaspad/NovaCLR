#include "metadata/image.h"
#include "novaclr.h"
#include "vm/managed_calls.h"
#include "vm/typed/imported_static_value.h"
#include "vm/typed/module_index.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm;

struct Row {
    unsigned guest;
    std::string method;
    int32_t input;
    int32_t status;
    int32_t expected;
};
using Trace = std::array<std::vector<Row>, 3>;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

metadata::Image load(const char* path) {
    std::ifstream input(path, std::ios::binary);
    check(input.good(), path);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    return metadata::parse_image(bytes.data(), bytes.size());
}

Trace read_trace(const char* path) {
    Trace result;
    std::ifstream input(path);
    const unsigned counts[] = {56, 10, 26};
    for (unsigned phase = 0; phase < result.size(); ++phase) {
        for (unsigned i = 0; i < counts[phase]; ++i) {
            Row row{};
            unsigned tag = 0;
            check((input >> tag >> row.guest >> row.method >> row.input >> row.status >> row.expected) &&
                  row.guest < 2 && tag == phase && (!row.status || (row.status == 6 && row.expected == 111111)),
                  "invalid reference row");
            result.at(phase).push_back(row);
        }
    }
    input >> std::ws;
    check(input.eof(), "trailing rows");
    return result;
}

const char* owner(unsigned guest) { return guest ? "Guest" : "Shared.Home"; }

void public_run(const metadata::Image& store, const metadata::Image& client, const Trace& trace, unsigned first) {
    uint64_t context = 0;
    check(!novaclr_create(NOVACLR_ABI_V1, &context) && context, "create context");
    try {
        const metadata::Image* files[] = {&store, &client};
        uint64_t images[2]{};
        for (auto i : {first, first ^ 1u}) {
            const auto& data = files[i]->bytes;
            check(!novaclr_load(context, data.data(), static_cast<uint32_t>(data.size()), &images[i]), "load");
        }
        const auto invoke = [&](const Row& row) {
            uint64_t method = 0;
            check(!novaclr_resolve(context, images[row.guest], owner(row.guest), row.method.c_str(),
                                    "i32(i32)", &method), row.method.c_str());
            int32_t output = 111111;
            const auto status = novaclr_invoke_i32(context, method, &row.input, 1, &output);
            if (status != row.status || output != row.expected) {
                std::cerr << row.method << " status=" << status << " result=" << output
                          << " expected=" << row.status << "/" << row.expected << '\n';
                throw std::runtime_error("public replay mismatch");
            }
        };
        invoke({1, "Reject", 1, 5, 111111});
        // The public context remains on its creating thread.
        for (auto phase : {0u, 2u}) for (const auto& row : trace[phase]) invoke(row);
    } catch (...) {
        (void)novaclr_destroy(context);
        throw;
    }
    check(!novaclr_destroy(context), "destroy context");
}

const metadata::Method& method(const metadata::Image& image, unsigned guest, const char* name) {
    const metadata::Method* result = nullptr;
    check(!metadata::resolve_method(image, owner(guest), name, "i32(i32)", result), name);
    return *result;
}

struct Session {
    const metadata::Image& store;
    const metadata::Image& client;
    typed::ModuleIndex modules[2]{};
    typed::StaticState states[2]{};

    typed::Plan plan(unsigned guest, const char* name) {
        const auto& file = guest ? client : store;
        return modules[guest].compile(file, method(file, guest, name), {&store, &client});
    }

    int32_t invoke(unsigned guest, const char* name, int32_t input = 0) {
        const auto body = plan(guest, name);
        const typed::StaticImages images{body.dependencies.get(), {{&store, &states[0]}, {&client, &states[1]}}};
        return typed::execute_with_images(body, &input, 1, 100000, 64, states[guest], images);
    }
};

void internal_run(Session& session, const Trace& trace) {
    unsigned faults = 0;
    const auto replay = [&](unsigned phase) {
        for (const auto& row : trace[phase]) {
            try {
                const auto output = session.invoke(row.guest, row.method.c_str(), row.input);
                check(!row.status && output == row.expected, row.method.c_str());
            } catch (const ir::Error& error) {
                if (error.status != 6 || row.status != 6 || std::string_view(error.reason) !=
                    (row.method == "Fault" || row.method == "NestedFault"
                        ? "System.DivideByZeroException" : "System.NullReferenceException")) throw;
                ++faults;
            }
        }
    };
    replay(0);
    // Serialized transfer of internal execution rights, including reclamation
    // of the worker's sole thread-static node after the worker exits.
    const auto before = session.invoke(0, "Collect");
    std::packaged_task<void()> task([&] { replay(1); });
    auto done = task.get_future();
    std::thread worker(std::move(task));
    worker.join();
    done.get();
    check(session.invoke(0, "Collect") == before, "exited thread retained static roots");
    replay(2);
    check(faults == 4, "fault count");
}

template<class F>
void reject(F action, const char* reason) {
    try {
        action();
    } catch (const ir::Error& error) {
        if (error.status == 3 && std::string_view(error.reason) == reason) return;
        throw;
    }
    throw std::runtime_error("accepted invalid value projection");
}

void reject_store(Session& session, const char* reader, const char* reason, bool nested = false) {
    const auto& client = session.client;
    const auto* writer = nested ? "NestedCopy" : "Copy";
    const auto store = method(client, 1, writer).il_offset + (nested ? 25 : 5);
    const auto load_at = method(client, 1, reader).il_offset + (nested ? 10 : 0);
    check(client.bytes.at(store) == (nested ? 0x7d : 0x80) &&
          client.bytes.at(load_at) == (nested ? 0x7c : 0x7f), "unexpected fixture IL");
    auto bytes = client.bytes;
    for (size_t i = 1; i <= 4; ++i) bytes.at(store + i) = client.bytes.at(load_at + i);
    const auto corrupt = metadata::parse_image(bytes.data(), bytes.size());
    Session denied{session.store, corrupt};
    reject([&] { (void)denied.plan(1, writer); }, reason);
}

void negatives(Session& session) {
    reject_store(session, "Frozen", "store to readonly field");
    reject_store(session, "Other", "operand type mismatch");
    reject_store(session, "NestedFrozen", "store through readonly imported value", true);
    reject_store(session, "NestedTwin", "operand type mismatch", true);
    auto plan = session.plan(1, "Read");
    auto& target = session.states[0];
    auto& caller = session.states[1];
    typed::StaticImages images{plan.dependencies.get(), {{&session.store, &target}, {&session.client, &caller}}};
    const auto probe = [&] {
        const int32_t input = 0;
        return typed::execute_with_images(plan, &input, 1, 100000, 64, caller, images);
    };
    images.generation = nullptr;
    reject(probe, "stale imported static owner");
    images.generation = plan.dependencies.get();
    images.states.at(&session.store) = &caller;
    reject(probe, "unbound imported static storage");
    images.states.at(&session.store) = &target;
    bool checked = false;
    for (auto& entry : plan.fields) {
        auto& field = entry.second;
        if (!typed::imported_static_value::member(entry.first) || field.type.kind != typed::Kind::Object) continue;
        const auto original = field;
        field.read_only = !field.read_only;
        reject(probe, "invalid imported value member");
        field = original;
        field.type.token = field.owner;
        reject(probe, "invalid imported value edge");
        field = original;
        checked = true;
        break;
    }
    auto nested = session.plan(1, "Nested");
    const auto& code = nested.methods.at(nested.entry).code;
    const auto first = code.at(2).operand;
    const auto twin = session.plan(1, "NestedTwin");
    const auto wrong = twin.methods.at(twin.entry).code.at(2).operand;
    check(code.at(2).op == 0x7c && nested.fields.at(first).type != twin.fields.at(wrong).type,
          "unexpected nested member fixture");
    images.generation = nested.dependencies.get();
    const auto run_nested = [&] {
        const int32_t input = 0;
        (void)typed::execute_with_images(nested, &input, 1, 100000, 64, caller, images);
    };
    // An independently loaded copy can share every token and the MVID.
    // It still cannot supply the original plan's defining static state.
    const auto& bytes = session.store.bytes;
    const auto duplicate = metadata::parse_image(bytes.data(), bytes.size());
    images.states.erase(&session.store);
    images.states.emplace(&duplicate, &target);
    reject(run_nested, "unbound imported static storage");
    images.states.erase(&duplicate);
    images.states.emplace(&session.store, &target);
    nested.fields.at(first).type = twin.fields.at(wrong).type;
    reject(run_nested, "invalid imported nested value edge");
    images.generation = plan.dependencies.get();
    check(checked && !target.heap && !caller.heap && target.closed_keys.empty() && caller.closed_keys.empty(),
          "invalid plan changed static state");
    check(probe() == 1007 && session.invoke(0, "Count") == 1, "projection recovery");
}

void live_roots(Session& session) {
    const auto live = [&] { return session.invoke(0, "Collect"); };
    const auto base = live();
    check(session.invoke(1, "Isolate", 87) == 87, "install sole value");
    const auto retained = live();
    check(retained > base, "missing defining-image root");
    check(session.invoke(1, "Hold") == 87 && live() == retained, "lost or duplicated generic value root");
    check(session.invoke(1, "Drop") == 0 && live() == base, "unreleased generic value root");
    // Two self-referential nodes in sibling fields have different offsets,
    // even though both fields share the same embedded Packet declaration.
    const auto both = base + 2 * (retained - base);
    check(session.invoke(1, "Nested") == 3120 && live() == both, "nested roots");
    check(session.invoke(1, "NestedMove") == 20 && live() == both, "nested root transfer");
    check(session.invoke(1, "NestedReleaseFirst") == 12 && live() == retained, "sibling root lost");
    check(session.invoke(1, "NestedDrop") == 0 && live() == base, "nested roots retained");
}
}

int main(int argc, char** argv) try {
    if (argc != 4) return 2;
    const auto store = load(argv[1]), client = load(argv[2]);
    const auto trace = read_trace(argv[3]);
    Session errors{store, client}, gc{store, client}, replay{store, client};
    negatives(errors);
    live_roots(gc);
    internal_run(replay, trace);
    public_run(store, client, trace, 0);
    public_run(store, client, trace, 1);
    std::cout << "ImportedValues contexts=2 public_rows=164 internal_rows=92 invalid=10 gc=8\n";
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
