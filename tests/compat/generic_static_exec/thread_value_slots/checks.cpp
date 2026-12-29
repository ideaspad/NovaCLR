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

using Trace = std::array<std::vector<Row>, 9>;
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
        const auto invalid = resolve("Unsupported");
        check(novaclr_invoke_i32(context, invalid, inputs, 1, outputs) == 5 &&
              outputs[0] == sentinel && outputs[1] == sentinel, "erased field single");
        check(novaclr_invoke_i32_batch(context, invalid, inputs, 1, 2, outputs) == 5 &&
              outputs[0] == sentinel && outputs[1] == sentinel, "erased field batch");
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
    const auto field_id = [](const typed::Plan& plan, uint32_t opcode) {
        for (const auto& ins : plan.methods.at(plan.entry).code) {
            if (ins.op == opcode) return ins.operand;
        }
        throw std::runtime_error("unexpected static value IL");
    };
    const auto& install = plans.at("Install");
    const auto slot = field_id(install, 0x80);
    const auto& tag = plans.at("ReadTag");
    const auto other = tag.fields.at(field_id(tag, 0x7e)).type;
    check(other.kind == typed::Kind::Struct && other != install.fields.at(slot).type, "bad replacement type");

    const auto refuse = [&](const typed::Plan& plan, std::string_view reason) {
        try {
            typed::verify(module, plan, plan.methods.at(plan.entry));
        } catch (const ir::Error& error) {
            if (error.status == 3 && error.reason == reason) return;
            throw;
        }
        throw std::runtime_error("invalid static value plan accepted");
    };
    auto stale = install;
    stale.fields.at(slot).type = other;
    refuse(stale, "closed static field disagrees with source IL");
    auto ephemeral = install;
    ephemeral.reference_statics = false;
    refuse(ephemeral, "missing static value image state");

    auto changed = image.bytes;
    const auto row = install.fields.at(slot).definition & 0xffffffu;
    changed.at(module.tables.offset(4, row, 0)) |= 0x20;
    const auto frozen = metadata::parse_image(changed.data(), changed.size());
    try {
        (void)compile_case(frozen, "Install");
    } catch (const ir::Error& error) {
        if (error.status == 3 && std::string_view(error.reason) == "store to readonly field") return;
        throw;
    }
    throw std::runtime_error("accepted store to readonly static value");
}

void replay(const Trace& trace, const Plans& plans) {
    typed::StaticState state;
    const auto invoke = [&](const std::string& name, int32_t x) {
        return typed::execute(plans.at(name), &x, 1, 100000, 64, &state);
    };
    const auto live = [&] { return invoke("LiveBytes", 0); };
    const auto base = live();
    int64_t graph = 0;
    unsigned faults = 0;
    const auto step = [&](unsigned phase) {
        for (const auto& row : trace.at(phase)) {
            try {
                const auto value = invoke(row.method, row.input);
                if (row.status || value != row.expected) {
                    throw std::runtime_error("phase " + std::to_string(phase) + " " + row.method +
                        " expected " + std::to_string(row.expected) + " got " + std::to_string(value));
                }
            } catch (const ir::Error& error) {
                if (error.status != 6 || row.status != 6 || row.method != "Fault" ||
                    std::string_view(error.reason) != "System.DivideByZeroException") throw;
                ++faults;
            }
            // One Cell with a self-edge and two arrays form a graph. Measure it
            // when first published. A value copy must not duplicate this graph.
            if (!phase && row.method == "Direct") graph = live() - base;
        }
        const auto bytes = live() - base;
        constexpr unsigned graphs[] = {4, 7, 10, 7, 5, 3, 0, 2, 0};
        if (graph <= 0 || bytes != graph * graphs[phase]) {
            throw std::runtime_error("live bytes phase " + std::to_string(phase) +
                " expected " + std::to_string(graph * graphs[phase]) + " got " + std::to_string(bytes));
        }
    };
    step(0);
    worker([&] {
        step(1);
        const auto before = state.closed_keys.size();
        worker([&] { step(2); });
        step(3);
        check(before == state.closed_keys.size(), "nested worker retained static keys");
    });
    step(4);
    step(5);
    step(6);
    const auto slots = state.closed_keys.size();
    worker([&] { step(7); });
    step(8);
    check(faults == 1 && state.closed_keys.size() == slots, "worker slot reclamation");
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
    constexpr unsigned counts[] = {17, 16, 12, 7, 10, 6, 7, 9, 4};
    for (unsigned phase = 0; phase < trace.size(); ++phase) {
        for (unsigned i = 0; i < counts[phase]; ++i) {
            Row row{};
            unsigned tag = 0;
            check((rows >> tag >> row.method >> row.input >> row.expected >> row.status) && tag == phase &&
                  row.status == (row.method == "Fault" ? 6 : 0), "invalid trace");
            if (!plans.count(row.method)) plans.emplace(row.method, compile_case(image, row.method.c_str()));
            trace[phase].push_back(std::move(row));
        }
    }
    rows >> std::ws;
    check(rows.eof() && plans.size() == 24, "incomplete or extra trace");
    reject_changed_fields(image, plans);
    for (unsigned i = 0; i < 2; ++i) {
        public_prefix(bytes, trace);
        replay(trace, plans);
    }
    std::cout << "ThreadValues contexts=2 public_rows=34 rejected=6 mutations=3 states=2 rows=176 failures=2\n";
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
