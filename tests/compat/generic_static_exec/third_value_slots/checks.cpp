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

enum ImageId : unsigned { parts, store, guest };
using Files = std::array<const metadata::Image*, 3>;
constexpr const char* names[] = {"Parts.Home", "Shared.Home", "Guest"};

void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

metadata::Image read_image(const char* path) {
    std::ifstream input(path, std::ios::binary);
    require(input.good(), path);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct Request {
    unsigned image;
    std::string method;
    int32_t input, status, output;
};
using Trace = std::array<std::vector<Request>, 3>;

Trace reference(const char* path) {
    std::ifstream input(path);
    Trace trace;
    const unsigned counts[] = {39, 10, 18};
    for (unsigned phase = 0; phase < trace.size(); ++phase) {
        for (unsigned i = 0; i < counts[phase]; ++i) {
            unsigned actual = 0;
            Request row{};
            require((input >> actual >> row.image >> row.method >> row.input >> row.status >> row.output) &&
                    phase == actual && row.image < 3 && (!row.status || (row.status == 6 && row.output == 111111)),
                    "invalid oracle row");
            trace[phase].push_back(row);
        }
    }
    input >> std::ws;
    require(input.eof(), "unexpected oracle rows");
    return trace;
}

void compare(const Request& row, int32_t status, int32_t value) {
    if (row.status == status && row.output == value) return;
    std::cerr << names[row.image] << '.' << row.method << " status=" << status << " result=" << value
              << " expected=" << row.status << '/' << row.output << '\n';
    throw std::runtime_error("oracle mismatch");
}

void public_replay(const Files& files, const Trace& trace, const std::array<unsigned, 3>& order) {
    uint64_t context = 0;
    require(!novaclr_create(NOVACLR_ABI_V1, &context) && context, "create");
    try {
        uint64_t images[3]{};
        for (auto id : order) {
            const auto& data = files.at(id)->bytes;
            require(!novaclr_load(context, data.data(), static_cast<uint32_t>(data.size()), &images[id]), "load");
        }
        for (auto phase : {0u, 2u}) {
            for (const auto& row : trace[phase]) {
                uint64_t method = 0;
                require(!novaclr_resolve(context, images[row.image], names[row.image], row.method.c_str(),
                                         "i32(i32)", &method), row.method.c_str());
                int32_t output = 111111;
                const auto status = novaclr_invoke_i32(context, method, &row.input, 1, &output);
                compare(row, status, output);
            }
        }
    } catch (...) {
        (void)novaclr_destroy(context);
        throw;
    }
    require(!novaclr_destroy(context), "destroy");
}

const metadata::Method& find_method(const metadata::Image& file, unsigned id, const char* name) {
    const metadata::Method* method = nullptr;
    require(!metadata::resolve_method(file, names[id], name, "i32(i32)", method), name);
    return *method;
}

struct Session {
    Files files;
    typed::ModuleIndex modules[3]{};
    typed::StaticState states[3]{};

    typed::Plan compile(unsigned id, const char* name) {
        const auto& file = *files.at(id);
        return modules[id].compile(file, find_method(file, id, name), {files[parts], files[store], files[guest]});
    }

    typed::StaticImages bindings(const typed::Plan& plan) {
        return {plan.dependencies.get(), {{files[parts], &states[parts]}, {files[store], &states[store]},
                                          {files[guest], &states[guest]}}};
    }

    int32_t call(unsigned id, const char* name, int32_t x = 0) {
        const auto plan = compile(id, name);
        const auto images = bindings(plan);
        return typed::execute_with_images(plan, &x, 1, 100000, 64, states[id], images);
    }
};

void internal_replay(Session& session, const Trace& trace) {
    const auto run = [&](unsigned phase) {
        for (const auto& row : trace[phase]) {
            try {
                compare(row, 0, session.call(row.image, row.method.c_str(), row.input));
            } catch (const ir::Error& error) {
                const auto expected = row.method == "Fault" ?
                    "System.DivideByZeroException" : "System.NullReferenceException";
                if (error.status != 6 || std::string_view(error.reason) != expected) throw;
                compare(row, error.status, 111111);
            }
        }
    };
    run(0);
    const auto before = session.call(store, "Collect");
    std::packaged_task<void()> task([&] { run(1); });
    auto done = task.get_future();
    std::thread worker(std::move(task));
    worker.join();
    done.get();
    require(session.call(store, "Collect") == before, "worker retained a thread static root");
    run(2);
}

void gc_checks(Session& test) {
    const auto live = [&](unsigned id) { return test.call(id, "Collect"); };
    const auto base = live(store);
    require(test.call(guest, "SetLocal", 3) == 3, "populate siblings");
    const auto both = live(store);
    require(test.call(guest, "ReleaseFirst") == 14, "sibling object");
    const auto one = live(store);
    require(one > base && both == base + 2 * (one - base), "sibling offsets");
    require(!test.call(guest, "DropLocal") && live(store) == base, "release sibling");
    const auto empty = live(parts);
    require(test.call(guest, "Set", 3) == 3 && live(store) == one, "shared child");
    require(test.call(guest, "Transfer") == 10, "transfer");
    // A live view in Parts keeps its counterpart in Store synchronized.
    require(live(store) == one && live(parts) == empty + (one - base), "lost peer");
    require(test.call(parts, "Read") == 310 && !test.call(guest, "Release"), "after transfer");
    require(live(parts) == empty && live(store) == base, "orphaned peer");
    require(live(guest) == 0, "caller retained a released projection");
}

template<class F>
void deny(F action, const char* reason) {
    try {
        action();
    } catch (const ir::Error& error) {
        if (error.status == 3 && std::string_view(error.reason) == reason) return;
        throw;
    }
    throw std::runtime_error("accepted invalid third-image projection");
}

void bad_assignment(const Files& files, const char* other, const char* reason) {
    const auto& input = *files[guest];
    const auto target = find_method(input, guest, "Assign").il_offset + 15;
    const auto source = find_method(input, guest, other).il_offset + 5;
    require(input.bytes.at(target) == 0x7d && input.bytes.at(source) == 0x7c, "unexpected field opcode");
    auto bytes = input.bytes;
    for (unsigned i = 1; i <= 4; ++i) bytes.at(target + i) = input.bytes.at(source + i);
    const auto changed = metadata::parse_image(bytes.data(), bytes.size());
    Session test{{files[parts], files[store], &changed}};
    deny([&] { (void)test.compile(guest, "Assign"); }, reason);
}

void wrong_assembly(const Files& files, const metadata::Image& other, const metadata::Image& shadow) {
    require(other.assembly_name != files[parts]->assembly_name && shadow.assembly_name == files[store]->assembly_name,
            "invalid assembly fixture");
    for (const auto* name : {"Read", "ReadLocal"}) {
        typed::ModuleIndex modules;
        try {
            (void)modules.compile(*files[guest], find_method(*files[guest], guest, name),
                                  {files[guest], &shadow, &other, files[parts]});
        } catch (const ir::Error& error) {
            if (error.status == 5 && std::string_view(error.reason) == "missing storage TypeRef") continue;
            throw;
        }
        throw std::runtime_error("accepted a same-name value in the wrong assembly");
    }
}

void negative_checks(Session& test) {
    bad_assignment(test.files, "Frozen", "store through readonly imported value");
    bad_assignment(test.files, "Twin", "operand type mismatch");
    auto plan = test.compile(guest, "ReadLocal");
    auto images = test.bindings(plan);
    const int32_t input = 0;
    const auto probe = [&] {
        (void)typed::execute_with_images(plan, &input, 1, 100000, 64, test.states[guest], images);
    };
    images.generation = nullptr;
    deny(probe, "stale imported static owner");
    images = test.bindings(plan);
    images.states.at(test.files[store]) = &test.states[guest];
    deny(probe, "unbound imported static storage");
    const auto& bytes = test.files[store]->bytes;
    const auto duplicate = metadata::parse_image(bytes.data(), bytes.size());
    images.states.erase(test.files[store]);
    images.states.emplace(&duplicate, &test.states[store]);
    deny(probe, "unbound imported static storage");
    images = test.bindings(plan);
    const auto& code = plan.methods.at(plan.entry).code;
    require(code.at(1).op == 0x7c, "unexpected nested fixture");
    auto& item = plan.fields.at(code.at(1).operand);
    const auto original = item;
    const auto twin = test.compile(guest, "Twin");
    const auto twin_key = twin.methods.at(twin.entry).code.at(1).operand;
    item.type = twin.fields.at(twin_key).type;
    deny(probe, "invalid imported nested value edge");
    item = original;
    item.read_only = !item.read_only;
    deny(probe, "invalid imported value member");
    item = original;
    bool changed = false;
    for (auto& entry : plan.fields) {
        auto& field = entry.second;
        if (field.type.kind != typed::Kind::Object || !typed::imported_static_value::member(entry.first)) continue;
        const auto type = field.type;
        field.type.token = field.owner;
        deny(probe, "invalid imported value edge");
        field.type = type;
        changed = true;
        break;
    }
    require(changed, "missing object edge");
    auto mixed = test.compile(guest, "MoveLocal");
    const auto& move = mixed.methods.at(mixed.entry).code;
    require(move.at(0).op == 0x7f && move.at(1).op == 0x7f, "unexpected transfer code");
    mixed.fields.at(move.at(0).operand).type = mixed.fields.at(move.at(1).operand).type;
    images = test.bindings(mixed);
    deny([&] {
        (void)typed::execute_with_images(mixed, &input, 1, 100000, 64, test.states[guest], images);
    }, "incorrect imported static value declaration");
    for (const auto& state : test.states)
        require(!state.heap && state.closed_keys.empty(), "invalid view changed storage");
    require(test.call(store, "Put", 5) == 5 && test.call(guest, "ReadLocal") == 524 &&
            test.call(store, "Count") == 1, "first local use after rejected projections");
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc != 7) return 2;
    const auto first = read_image(argv[1]), second = read_image(argv[2]), third = read_image(argv[3]);
    const Files files{&first, &second, &third};
    const auto trace = reference(argv[4]);
    Session replay{files}, gc{files}, invalid{files};
    internal_replay(replay, trace);
    gc_checks(gc);
    negative_checks(invalid);
    wrong_assembly(files, read_image(argv[5]), read_image(argv[6]));
    public_replay(files, trace, {parts, store, guest});
    public_replay(files, trace, {guest, store, parts});
    public_replay(files, trace, {store, parts, guest});
    std::cout << "ThirdValues contexts=3 public_rows=171 internal_rows=67 invalid=11 gc=11\n";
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
