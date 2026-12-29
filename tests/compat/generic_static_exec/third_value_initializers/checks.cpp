#include "metadata/image.h"
#include "novaclr.h"
#include "vm/managed_calls.h"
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

enum ImageId : unsigned { parts, store, guest };
constexpr const char* owners[] = {"Parts.Home", "Shared.Home", "Guest"};
using Files = std::array<const metadata::Image*, 3>;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

metadata::Image read_file(const char* file) {
    std::ifstream input(file, std::ios::binary);
    check(input.good(), file);
    const std::vector<uint8_t> data((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    return metadata::parse_image(data.data(), data.size());
}

struct Row {
    unsigned image;
    std::string name;
    int32_t value, status, result;
};
using Trace = std::array<std::vector<Row>, 3>;

Trace read_trace(const char* path) {
    Trace trace;
    std::ifstream in(path);
    const unsigned counts[] = {27, 8, 22};
    for (unsigned phase = 0; phase < trace.size(); ++phase) {
        for (unsigned i = 0; i < counts[phase]; ++i) {
            unsigned stage = 0;
            Row row{};
            check((in >> stage >> row.image >> row.name >> row.value >> row.status >> row.result) &&
                  stage == phase && (row.image == guest || row.image == store) &&
                  (row.status == 0 || (row.status == 6 && row.result == 111111)), "invalid reference row");
            trace[phase].push_back(row);
        }
    }
    in >> std::ws;
    check(in.eof(), "unexpected reference rows");
    return trace;
}

void compare(const Row& row, int32_t status, int32_t result) {
    if (status == row.status && result == row.result) return;
    std::cerr << owners[row.image] << '.' << row.name << '(' << row.value << ") actual=" << status << '/'
              << result << " expected=" << row.status << '/' << row.result << '\n';
    throw std::runtime_error("reference mismatch");
}

void public_replay(const Files& files, const std::array<unsigned, 3>& order, const Trace& trace) {
    uint64_t context = 0;
    check(!novaclr_create(NOVACLR_ABI_V1, &context) && context, "create");
    try {
        uint64_t loaded[3]{};
        for (auto image : order) {
            const auto& data = files.at(image)->bytes;
            check(!novaclr_load(context, data.data(), static_cast<uint32_t>(data.size()), &loaded[image]), "load");
        }
        const auto invoke = [&](const Row& row) {
            uint64_t method = 0;
            check(!novaclr_resolve(context, loaded[row.image], owners[row.image], row.name.c_str(),
                                    "i32(i32)", &method), row.name.c_str());
            int32_t result = 111111;
            const auto status = novaclr_invoke_i32(context, method, &row.value, 1, &result);
            compare(row, status, result);
        };
        invoke({guest, "Block", 0, 5, 111111});
        invoke({guest, "Unrelated", 0, 5, 111111});
        invoke({guest, "DetachedNumber", 0, 5, 111111});
        invoke({store, "Denied", 0, 0, 0});
        for (unsigned phase : {0u, 2u}) for (const auto& row : trace[phase]) invoke(row);
    } catch (...) {
        (void)novaclr_destroy(context);
        throw;
    }
    check(!novaclr_destroy(context), "destroy");
}

struct Session {
    Files files;
    typed::ModuleIndex modules[3]{};
    typed::StaticState states[3]{};

    typed::Plan prepare(unsigned image, const char* name) {
        const auto& source = *files.at(image);
        const metadata::Method* method = nullptr;
        check(!metadata::resolve_method(source, owners[image], name, "i32(i32)", method), name);
        return modules[image].compile(source, *method, {files[parts], files[store], files[guest]});
    }

    typed::StaticImages bindings(const typed::Plan& plan) {
        return {plan.dependencies.get(), {{files[parts], &states[parts]}, {files[store], &states[store]},
                                          {files[guest], &states[guest]}}};
    }

    int32_t call(unsigned image, const char* name, int32_t x = 0) {
        const auto plan = prepare(image, name);
        const auto images = bindings(plan);
        return typed::execute_with_images(plan, &x, 1, 100000, 64, states[image], images);
    }
};

void internal_replay(Session& test, const Trace& trace) {
    const auto replay = [&](unsigned phase) {
        for (const auto& row : trace[phase]) {
            try {
                compare(row, 0, test.call(row.image, row.name.c_str(), row.value));
            } catch (const ir::Error& error) {
                const auto expected = row.name == "Fail" ? "System.TypeInitializationException" :
                                                            "System.NullReferenceException";
                if (error.status != 6 || std::string_view(error.reason) != expected) throw;
                compare(row, error.status, 111111);
            }
        }
    };
    replay(0);
    const auto live = test.call(store, "Collect");
    std::packaged_task<void()> task([&] { replay(1); });
    auto done = task.get_future();
    std::thread worker(std::move(task));
    worker.join();
    done.get();
    check(test.call(store, "Collect") == live, "exited worker retained a value graph");
    replay(2);
}

template<class F>
void expect(F action, int status, const char* reason) {
    try {
        action();
    } catch (const ir::Error& error) {
        if (error.status == status && std::string_view(error.reason) == reason) return;
        throw;
    }
    throw std::runtime_error(reason);
}

void check_live(Session& test) {
    const auto collect = [&] { return test.call(store, "Collect"); };
    const auto base = collect();
    // A scalar read can be the first operation. The initiating plan need
    // not contain any of the projected object or aggregate descriptors.
    check(test.call(guest, "Start") == 27, "scalar first use");
    const auto one = collect();
    check(one > base && test.call(guest, "Trigger", 3) == 333130 && collect() == one, "borrowed value");
    check(test.call(guest, "Work", 3) == 23 && collect() == base + 2 * (one - base), "thread root");
    check(!test.call(guest, "Drop") && collect() == one, "cached value lost");
    check(test.call(store, "Cached") == 3130 && !test.call(guest, "ClearCached") && collect() == base,
          "orphan cycle in store");
    check(!test.call(guest, "Collect") && !test.call(parts, "Collect"), "orphaned peer");
    const auto fail = [&] { (void)test.call(guest, "Fail"); };
    expect(fail, 6, "System.TypeInitializationException");
    check(collect() == one && test.call(store, "Saved") == 19, "failed initializer lost a published graph");
    expect(fail, 6, "System.TypeInitializationException");
    check(collect() == one && test.call(guest, "Saved") == 19 && test.call(store, "Fails") == 1,
          "cached fault allocated or retried");
}

void invalid(Session& test) {
    auto plan = test.prepare(guest, "Read");
    auto images = test.bindings(plan);
    const int32_t x = 0;
    const auto invoke = [&] {
        (void)typed::execute_with_images(plan, &x, 1, 100000, 64, test.states[guest], images);
    };
    images.generation = nullptr;
    expect(invoke, 3, "stale imported static owner");
    images = test.bindings(plan);
    images.states.at(test.files[store]) = &test.states[guest];
    expect(invoke, 3, "unbound imported static storage");
    images = test.bindings(plan);
    const auto& source = test.files[store]->bytes;
    const auto duplicate = metadata::parse_image(source.data(), source.size());
    images.states.erase(test.files[store]);
    images.states.emplace(&duplicate, &test.states[store]);
    expect(invoke, 3, "unbound imported static storage");
    images = test.bindings(plan);
    check(plan.closed_owners.size() == 1, "unexpected number of owners");
    auto& owner = plan.closed_owners.begin()->second;
    const auto original = owner;
    owner.initializer = 0x0600ffffu;
    expect(invoke, 3, "imported initializer definition mismatch");
    owner = original;
    owner.identity.resize(1);
    expect(invoke, 3, "imported initializer definition mismatch");
    owner = original;
    for (const auto* name : {"Block", "Unrelated"}) {
        expect([&] { (void)test.call(guest, name); }, 5, "imported initializer needs persistent reference storage");
    }
    expect([&] { (void)test.call(guest, "DetachedNumber"); }, 5, "unbound external method");
    for (const auto& state : test.states) {
        check(!state.heap && state.closed_keys.empty() && state.initializers.empty(), "invalid plan changed state");
    }
    check(!test.call(store, "Denied") && !test.call(store, "Count"), "invalid initializer ran");
    check(test.call(guest, "Other") == 1618 && test.call(guest, "Long") == 1118 &&
          test.call(store, "Count") == 101, "mirror first use");
    check(test.call(store, "Read") == 2718 && test.call(guest, "Read") == 2718 &&
          test.call(store, "Count") == 202, "closed identity after recovery");
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc != 5) return 2;
    const auto a = read_file(argv[1]), b = read_file(argv[2]), c = read_file(argv[3]);
    const Files files{&a, &b, &c};
    const auto trace = read_trace(argv[4]);
    Session replay{files}, live{files}, rejected{files};
    internal_replay(replay, trace);
    check_live(live);
    invalid(rejected);
    public_replay(files, {parts, store, guest}, trace);
    public_replay(files, {guest, store, parts}, trace);
    public_replay(files, {store, guest, parts}, trace);
    std::cout << "ThirdInitializers contexts=3 public_rows=147 internal_rows=57 invalid=8 gc=10\n";
} catch (const novaclr::ir::Error& error) {
    std::cerr << "status=" << error.status << " IL=" << error.il_offset << ' ' << error.reason << '\n';
    return 1;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << "metadata=" << error.status << ' ' << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
