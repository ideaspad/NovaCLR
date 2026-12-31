#include "bcl/net10/clone_view.h"
#include "il/decode.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr;
using Index = std::uint32_t;

void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

template<class Op>
void reject(Error code, const Op& op) {
    try {
        op();
    } catch (const Failure& f) {
        require(f.code == code, f.reason);
        return;
    }
    throw std::runtime_error("invalid access succeeded");
}

struct Input {
    std::vector<std::uint8_t> data;
    explicit Input(const std::filesystem::path& path) {
        std::ifstream stream(path, std::ios::binary | std::ios::ate);
        const std::streamoff n = stream.tellg();
        require(n > 0 && n <= UINT32_MAX, "invalid size");
        data.resize(static_cast<std::size_t>(n));
        stream.seekg(0);
        stream.read(reinterpret_cast<char*>(data.data()), n);
        require(stream.good(), "read failed");
    }
    Bytes bytes() const { return {data.data(), static_cast<Index>(data.size())}; }
};

using bcl::net10::Service;

struct Trace {
    Index clone = 0, extent = 0, bulk = 0, move = 0;
    Index entries = 0, allocations = 0, sizes = 0, barriers = 0, raw = 0;

    explicit Trace(const prepare::CallPlan& plan) {
        for (const auto& method : plan.methods) {
            if (method.definition.image != 1) continue;
            switch (method.definition.token) {
            case 0x060006ec: clone = method.id; break;
            case 0x06008115: extent = method.id; break;
            case 0x0600036c: bulk = method.id; break;
            case 0x06001eab: move = method.id; break;
            }
            if (method.id == clone || method.id == extent) {
                const auto& image = plan.instances->scope().image(1);
                const auto code = il::decode(image.body(method.definition.token).il);
                const auto& issued = method.checked.instructions;
                require(issued.size() == code.size(), "dropped original IL");
                for (std::size_t i = 0; i < code.size(); ++i) {
                    require(code[i].il_offset == issued[i].il_offset, "changed original IL boundary");
                }
            }
        }
        require(clone && extent && bulk && move, "omitted a required CoreLib method");
    }

    static void observe(void* context, Index id, Index pc, Index il) noexcept {
        auto& self = *static_cast<Trace*>(context);
        if (!pc) {
            if (id == self.clone) ++self.entries;
            if (id == self.extent) ++self.sizes;
            if (id == self.bulk) ++self.barriers;
            if (id == self.move) ++self.raw;
        }
        if (id == self.clone && il == 9) ++self.allocations;
    }
};

void check_denials(prepare::CallPlan& plan, const Trace& trace) {
    const auto& table = *plan.instances;
    Index tested = 0;
    vm::StaticState clean;
    const auto before = clean.retained_bytes();
    for (auto& method : plan.methods) {
        if (method.id != trace.clone && method.id != trace.extent) continue;
        for (auto& site : method.checked.sites) {
            if (!bcl::net10::clone_service(static_cast<Service>(site.binding.service))) continue;
            require(bcl::net10::clone_site(table, method.id, site), "lost trusted binding");
            require(!bcl::net10::clone_site(table, plan.entry, site), "user was granted layout access");
            const auto saved = site;
            site.binding.service = static_cast<Index>(site.il_offset == 9
                ? Service::CloneHandle : Service::AllocateClone);
            reject(Error::Unsupported, [&] { (void)runtime::compile_calls(plan, clean); });
            site = saved;
            // Tamper controls: missing/duplicate/wrong-type root, readonly_byref,
            // wrong destination, host_callback, writes_last_argument, shifted offset.
            {
                auto bad = saved;
                bad.roots.erase(std::remove_if(bad.roots.begin(), bad.roots.end(),
                    [&](ir::Root r) { return r.slot == bad.source; }), bad.roots.end());
                require(!bcl::net10::clone_site(table, method.id, bad), "missing root accepted");
                if (saved.il_offset == 9) {
                    site = bad;
                    reject(Error::Unsupported, [&] { (void)runtime::compile_calls(plan, clean); });
                    site = saved;
                }
            }
            {
                auto bad = saved;
                bad.roots.push_back({bad.source, bad.binding.parameters.front()});
                require(!bcl::net10::clone_site(table, method.id, bad), "duplicate root accepted");
            }
            {
                auto bad = saved;
                bad.binding.parameters.front().readonly_byref = true;
                require(!bcl::net10::clone_site(table, method.id, bad), "readonly param accepted");
            }
            {
                auto bad = saved;
                bad.result.readonly_byref = true;
                bad.binding.value.readonly_byref = true;
                require(!bcl::net10::clone_site(table, method.id, bad), "readonly result accepted");
            }
            {
                auto bad = saved;
                bad.destination = bad.destination ? 0u : 1u;
                require(!bcl::net10::clone_site(table, method.id, bad), "wrong destination accepted");
            }
            {
                auto bad = saved;
                bad.binding.host_callback = true;
                require(!bcl::net10::clone_site(table, method.id, bad), "host_callback accepted");
            }
            {
                auto bad = saved;
                bad.binding.writes_last_argument = true;
                require(!bcl::net10::clone_site(table, method.id, bad), "writes_last_argument accepted");
            }
            {
                auto bad = saved;
                ++bad.il_offset;
                require(!bcl::net10::clone_site(table, method.id, bad), "shifted offset accepted");
            }
            ++tested;
        }
    }
    require(tested == 12 && clean.retained_bytes() == before, "missing or effectful service rejection");
}

void allocation_failure(types::InstantiationTable& table, types::LayoutTable& layouts,
                        const prepare::CallPlan& plan) {
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts, 1u << 20, 1);
    runtime::ManagedServices services{table, layouts, heap};
    runtime::CallStatus status;
    const auto program = runtime::compile_calls(plan, state);
    Trace trace(plan);
    interp::Execution execution{10000};
    execution.method_trace = Trace::observe;
    execution.user = &trace;
    const std::int32_t input = 11;
    try {
        (void)runtime::invoke_calls(program, state, &input, 1, execution, {}, &status, &services);
        require(false, "clone over budget succeeded");
    } catch (const Failure& f) {
        require(f.code == Error::LimitExceeded && f.image_index == 1 && f.token == 0x060006ec &&
                f.il_offset == 9 && f.steps == execution.executed, "wrong allocation failure origin");
    }
    require(trace.allocations == 1 && !trace.sizes && !trace.raw && !trace.barriers &&
            status.pressure_collections == 1 && status.faulted && heap.heap().live_objects() == 1,
            "allocation replayed, lost source or published an incomplete target");
}

void sample(types::InstantiationTable& table, types::LayoutTable& layouts,
            const std::string& name, std::int32_t input, std::int32_t expected) {
    const auto token = table.scope().image(0).resolve_i32("Independent.CloneCases", name, "i32(i32)");
    auto plan = prepare::plan_managed(table, table.entry({0, token}));
    Trace trace(plan);
    if (name == "Numbers" && input == 7) {
        check_denials(plan, trace);
        allocation_failure(table, layouts, plan);
    }
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    runtime::CallStatus status;
    const auto program = runtime::compile_calls(plan, state);
    interp::Execution execution{10000};
    execution.method_trace = Trace::observe;
    execution.user = &trace;
    const auto result = runtime::invoke_calls(program, state, &input, 1, execution, {}, &status, &services);
    std::printf("%s %d %d steps=%llu bulk=%u move=%u polls=%llu collections=%llu\n",
                name.c_str(), input, result, static_cast<unsigned long long>(execution.executed),
                trace.barriers, trace.raw, static_cast<unsigned long long>(status.gc_polls),
                static_cast<unsigned long long>(status.stress_collections));
    require(result == expected && trace.entries == 1 && trace.allocations == 1 &&
            trace.sizes == 1 && status.stress_collections > 0, "clone differential or trace failure");
    const bool raw = name == "Numbers" || name == "Empty";
    require(trace.raw == static_cast<Index>(raw) && trace.barriers == static_cast<Index>(!raw),
            "clone used an unexpected move path");
    require(status.gc_polls == (raw ? 0u : name == "Batches" ? 2u : 1u), "wrong barrier batch count");
    vm::CallStack empty(1, 1);
    vm::ManagedValues inactive(empty, heap.heap());
    const auto swept = heap.collect(state, inactive);
    require(swept.roots == 0 && heap.heap().live_objects() == 0, "clone retained after managed return");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 4, "expected fixture, framework and oracle");
        const metadata::CliImage image(Input(argv[1]).bytes());
        const std::filesystem::path fx(argv[2]);
        const loader::FrameworkInput core(Input(fx / "System.Private.CoreLib.dll").bytes(), "win-x64");
        const loader::FrameworkInput runtime(Input(fx / "System.Runtime.dll").bytes(), "win-x64");
        const loader::FrameworkInput collections(Input(fx / "System.Collections.dll").bytes(), "win-x64");
        const types::BindingScope scope({&image, &core.image(), &runtime.image(), &collections.image()},
                                        {&core, &runtime, &collections});
        types::InstantiationTable table(scope);
        types::LayoutTable layouts(table);
        std::ifstream oracle(argv[3]);
        std::string name;
        std::int32_t input, expected;
        Index count = 0;
        while (oracle >> name >> input >> expected) {
            sample(table, layouts, name, input, expected);
            ++count;
        }
        require(oracle.eof() && count == 10, "incomplete clone differential");
    } catch (const Failure& f) {
        std::fprintf(stderr, "%s at %08x IL_%04x\n", f.reason, f.token, f.il_offset);
        return 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
    return 0;
}
