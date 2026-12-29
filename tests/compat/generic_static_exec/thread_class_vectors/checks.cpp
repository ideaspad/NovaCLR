#include "metadata/image.h"
#include "metadata/type_spec.h"
#include "novaclr.h"
#include "vm/typed/plan.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm;

struct Row {
    std::string method;
    int32_t input;
    int32_t expected;
    int32_t status;
};

using Trace = std::array<std::vector<Row>, 10>;
using Plans = std::map<std::string, typed::Plan>;

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

template<class F>
void worker(F action) {
    // Only one thread can execute against this image at a time. The waiting
    // thread must retain its own roots while a nested thread runs and exits.
    std::packaged_task<void()> task(std::move(action));
    auto done = task.get_future();
    std::thread thread(std::move(task));
    thread.join();
    done.get();
}

typed::Plan compile_case(const metadata::Image& image, const char* name) {
    const metadata::Method* method = nullptr;
    check(!metadata::resolve_method(image, "Probe", name, "i32(i32)", method), name);
    return typed::compile(image, *method);
}

void public_prefix(const std::vector<uint8_t>& bytes, const Trace& trace) {
    uint64_t context = 0, image = 0;
    check(!novaclr_create(NOVACLR_ABI_V1, &context) && context, "create");
    try {
        check(!novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &image) && image, "load");
        const auto resolve = [&](const char* name) {
            uint64_t method = 0;
            check(!novaclr_resolve(context, image, "Probe", name, "i32(i32)", &method) && method, name);
            return method;
        };
        constexpr int32_t sentinel = 0x13579;
        int32_t outputs[] = {sentinel, sentinel};
        const int32_t inputs[] = {55, 44};
        const auto invalid = resolve("Jagged");
        check(novaclr_invoke_i32(context, invalid, inputs, 1, outputs) == 5 &&
              outputs[0] == sentinel && outputs[1] == sentinel, "jagged single");
        check(novaclr_invoke_i32_batch(context, invalid, inputs, 1, 2, outputs) == 5 &&
              outputs[0] == sentinel && outputs[1] == sentinel, "jagged batch");
        const auto reader = resolve("Read");
        worker([&] {
            check(novaclr_invoke_i32(context, reader, inputs, 1, outputs) == 8 &&
                  outputs[0] == sentinel, "cross-thread call");
        });
        for (const auto& row : trace.front()) {
            check(!novaclr_invoke_i32(context, resolve(row.method.c_str()), &row.input, 1, outputs) &&
                  outputs[0] == row.expected && outputs[1] == sentinel, row.method.c_str());
        }
    } catch (...) {
        (void)novaclr_destroy(context);
        throw;
    }
    check(!novaclr_destroy(context), "destroy");
}

void reject_changed_fields(const metadata::Image& image, const Plans& plans) {
    typed::Module module(image);
    const auto key = [&](const typed::Plan& plan, std::string_view name) {
        uint32_t result = 0;
        for (const auto& [token, field] : plan.fields) {
            if (!field.is_static || !field.owner_instance) continue;
            const auto row = field.definition & 0xffffffu;
            if (module.tables.string(module.tables.get(4, row, 1)) != name) continue;
            check(!result, "ambiguous static field");
            result = token;
        }
        check(result != 0, "missing static field");
        return result;
    };

    // Substitute Node<string>[] for Node<int>[] in three different field
    // declarations. The equal element layout cannot authorize another identity.
    const auto& other = plans.at("Other");
    const auto wrong = other.fields.at(key(other, "Items")).type;
    const auto reject = [&](const char* method, const char* name, std::string_view reason) {
        auto plan = plans.at(method);
        auto& field = plan.fields.at(key(plan, name));
        check(wrong != field.type && wrong.kind == field.type.kind, "unexpected vector types");
        field.type = wrong;
        try {
            typed::verify(module, plan, plan.methods.at(plan.entry));
        } catch (const ir::Error& error) {
            if (error.status == 3 && error.reason == reason) return;
            throw;
        }
        throw std::runtime_error("accepted mismatched static vector");
    };
    reject("Ref", "Items", "closed static field disagrees with source IL");
    reject("Ref", "Values", "closed vector element mismatch");
    reject("Imported", "Raw", "closed reference argument mismatch");

    // Both conditional branches must use managed addresses. Mark one of
    // them readonly and require rejection of the merged indirect store.
    const auto& writer = plans.at("Ref");
    const auto& reader = plans.at("Indirect");
    const auto require = [](const typed::Plan& plan, unsigned op, unsigned count) {
        unsigned found = 0;
        for (const auto& ins : plan.methods.at(plan.entry).code) {
            if (ins.op == op) ++found;
        }
        check(found == count, "unexpected conditional reference IL");
    };
    require(writer, 0x7f, 2);
    require(writer, 0x51, 1);
    require(reader, 0x7f, 2);
    require(reader, 0x50, 1);
    const auto row = writer.fields.at(key(writer, "Values")).definition & 0xffffffu;
    auto changed = image.bytes;
    changed.at(module.tables.offset(4, row, 0)) |= 0x20;
    const auto invalid = metadata::parse_image(changed.data(), changed.size());
    try {
        (void)compile_case(invalid, "Ref");
    } catch (const ir::Error& error) {
        if (error.status == 3 && std::string_view(error.reason) == "readonly static reference field") return;
        throw;
    }
    throw std::runtime_error("accepted indirect write through readonly alternative");
}

void replay(const Trace& trace, const Plans& plans) {
    typed::StaticState state;
    const auto invoke = [&](const std::string& name, int32_t x) {
        return typed::execute(plans.at(name), &x, 1, 100000, 64, &state);
    };
    const auto live = [&] { return invoke("LiveBytes", 0); };
    const int32_t base = live();
    int64_t pair = 0, failed = 0;
    unsigned faults = 0;
    const auto step = [&](unsigned phase) {
        for (const auto& row : trace.at(phase)) {
            try {
                const auto value = invoke(row.method, row.input);
                if (row.status || value != row.expected) {
                    throw std::runtime_error("stage " + std::to_string(phase) + " " + row.method +
                        " expected " + std::to_string(row.expected) + " got " + std::to_string(value));
                }
            } catch (const ir::Error& error) {
                if (error.status != 6 || row.status != 6 || row.method != "Fail" ||
                    std::string_view(error.reason) != "System.TypeInitializationException") throw;
                ++faults;
                if (faults == 1) failed = live() - base;
            }
            if (phase == 0 && row.method == "Read") pair = live() - base;
        }
        return live() - base;
    };
    const auto main = step(0);
    // Measure each graph in this image instead of assuming a byte layout.
    // Both slots in a pair refer to the same self-referential node. Local
    // and Values also alias one Token[] rather than keeping two arrays.
    const auto token = main - 2 * pair;
    check(pair > 0 && token > 0, "main thread lost its roots");
    worker([&] {
        const auto outer = step(1);
        const auto slots = state.closed_keys.size();
        check(outer == 5 * pair + 2 * token, "outer thread lost its roots");
        worker([&] { check(step(2) == 6 * pair + 3 * token, "inner thread lost its roots"); });
        check(step(3) == outer && slots == state.closed_keys.size(), "inner thread roots retained");
    });
    // One graph published through Shared survives, then only Raw owns it.
    check(step(4) == 3 * pair + token, "transferred graph lost after worker exit");
    check(step(5) == 0, "unreachable graphs retained after clearing all fields");
    worker([&] {
        const auto retained = step(6);
        check(failed > 0 && retained == 2 * failed, "initializer lost a private graph");
    });
    check(step(7) == 0 && faults == 3, "initializer lifetime or failure cache");
    worker([&] { check(step(8) == pair, "nested type lost or duplicated its array"); });
    check(step(9) == 0, "nested type retained an exited thread's root");
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc != 3) return 1;
    std::ifstream input(argv[1], std::ios::binary);
    std::ifstream rows(argv[2]);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    check(!bytes.empty() && bytes.size() <= UINT32_MAX && rows.good(), "missing input");
    const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    Trace trace;
    Plans plans;
    plans.emplace("LiveBytes", compile_case(image, "LiveBytes"));
    constexpr unsigned counts[] = {8, 11, 8, 4, 11, 7, 5, 3, 5, 3};
    for (unsigned phase = 0; phase < trace.size(); ++phase) {
        for (unsigned i = 0; i < counts[phase]; ++i) {
            Row row{};
            unsigned tag = 0;
            check((rows >> tag >> row.method >> row.input >> row.expected >> row.status) && tag == phase &&
                  row.status == (row.method == "Fail" ? 6 : 0), "invalid trace");
            if (!plans.count(row.method)) plans.emplace(row.method, compile_case(image, row.method.c_str()));
            trace[phase].push_back(std::move(row));
        }
    }
    rows >> std::ws;
    check(rows.eof() && plans.size() == 19, "incomplete or extra trace");
    reject_changed_fields(image, plans);
    for (unsigned i = 0; i < 2; ++i) {
        public_prefix(bytes, trace);
        replay(trace, plans);
    }
    std::cout << "ThreadClasses contexts=2 public_rows=16 rejected=6 mutations=4 states=2 rows=130 failures=6\n";
} catch (const novaclr::ir::Error& error) {
    std::cerr << "status=" << error.status << " token=" << std::hex << error.token <<
        " IL=" << error.il_offset << " " << error.reason << '\n';
    return 1;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << "metadata=" << error.status << " " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
