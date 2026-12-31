#include "bcl/net10/clone_view.h"
#include "il/decode.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/object_ops.h"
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


// Observed identities are not roots. The collector receives only the real
// invocation's frame map, exceptions, scoped temporary and VM-owned roots.
struct Observation {
    const runtime::CallProgram& program;
    vm::ManagedHeap& heap;
    vm::StaticState& state;
    bool boundary;
    bool split;
    gc::ObjectRef source{}, target{}, first{}, last{};
    Index hash = 0, polls = 0, allocations = 0, views = 0;
    bool separated = false, survived = false, source_retired = false;

    static void stop(void* user, const runtime::ManagedStop& pos, gc::CollectionStats* stats) {
        auto& self = *static_cast<Observation*>(user);
        if (!stats) {
            for (const auto& site : self.program.method(pos.method).code.sites) {
                if (site.il_offset == pos.il_offset) {
                    self.before(pos, site);
                    return;
                }
            }
            require(false, "Missing original site");
        }
        std::vector<gc::ObjectRef> extra;
        if (pos.temporary.address) extra.push_back(pos.temporary);
        pos.exceptions.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
            extra.push_back({address, generation});
        });
        *stats = self.heap.collect(self.state, pos.values, extra.data(), extra.size());
        auto& raw = self.heap.heap();
        if (self.separated && self.polls == 1) {
            require(raw.alive(self.first) && raw.alive(self.last), "Lost an exclusive child at split");
            self.survived = true;
        }
        if (self.boundary && self.polls == 2 && !raw.alive(self.source) && raw.alive(self.target)) {
            require(raw.alive(self.first) && raw.alive(self.last), "Missing target-only child");
            self.source_retired = true;
        }
    }

    void before(const runtime::ManagedStop& pos, const ir::ManagedSite& site) {
        const auto kind = static_cast<Service>(site.binding.service);
        auto& raw = heap.heap();
        if (kind == Service::AllocateClone) {
            ++allocations;
            source = pos.values.reference(0);
            hash = raw.try_identity_hash(source);
            require(hash != 0, "Source identity not installed");
        } else if (kind == Service::CloneData) {
            ++views;
            const auto object = pos.values.reference(site.source);
            if (object == source) return;
            target = object;
            heap.require_clone_pair(source, target);
            require(hash && raw.try_identity_hash(source) == hash, "Lost source hash");
            require(raw.try_identity_hash(target) == 0, "Copied identity hash");
            unsigned held = 0;
            heap.monitors().visit_roots([&](gc::ObjectRef owner) {
                require(owner == source, "Clone inherited a monitor");
                ++held;
            });
            require(held == 1, "Missing locked source");
            try {
                heap.monitors().exit(target);
                require(false, "Clone released the source monitor");
            } catch (const vm::ObjectFault& fault) {
                require(fault.kind == vm::FaultKind::SynchronizationLock, "Unexpected monitor fault");
            }
        } else if (kind == Service::PollGc) {
            ++polls;
            if (boundary) at_boundary();
        }
    }

    void at_boundary() {
        auto& raw = heap.heap();
        constexpr Index prefix = sizeof(std::uintptr_t);
        constexpr Index tail = 2048u * prefix;
        constexpr Index prior = tail - sizeof(std::uintptr_t);
        require(raw.length(source) == 1024 && raw.length(target) == 1024, "Bad lengths");
        if (polls == 1) {
            first = raw.read_reference(source, prefix);
            last = raw.read_reference(source, tail);
            const auto penultimate = raw.read_reference(source, prior);
            require(first.address && last.address && !(first == last) && penultimate.address,
                    "Missing markers");
            require(raw.read_reference(target, prefix) == first &&
                    raw.read_reference(target, prior) == penultimate &&
                    !raw.read_reference(target, tail).address, "Expected exactly 2047 copied slots");
            if (split) {
                raw.write_reference(source, prefix, {});
                separated = true;
            }
        } else {
            require(polls == 2 && raw.read_reference(target, tail) == last &&
                    raw.read_reference(target, prefix) == first, "Missing last slot or damaged first slot");
            if (split) {
                require(survived, "No collection at split");
                raw.write_reference(source, tail, {});
            }
        }
    }
};

void sample(types::InstantiationTable& table, types::LayoutTable& layouts,
            const std::string& name, std::int32_t input, std::int32_t expected, bool split = false) {
    const auto token = table.scope().image(0).resolve_i32("Unrelated.Ownership", name, "i32(i32)");
    auto plan = prepare::plan_managed(table, table.entry({0, token}));
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    runtime::CallStatus status;
    const auto program = runtime::compile_calls(plan, state);
    interp::Execution execution{100000};
    Observation observation{program, heap, state, name == "Boundary", split};
    runtime::CallLimits limits{};
    limits.stack_context = &observation;
    limits.managed_stop = Observation::stop;
    const auto result = runtime::invoke_calls(program, state, &input, 1, execution, limits, &status, &services);
    std::printf("%s %d %d split=%d steps=%llu polls=%llu collections=%llu allocations=%u views=%u\n",
                name.c_str(), input, result, split, static_cast<unsigned long long>(execution.executed),
                static_cast<unsigned long long>(status.gc_polls),
                static_cast<unsigned long long>(status.stress_collections), observation.allocations, observation.views);
    require(result == expected && status.stress_collections > 0, "Ownership differential failed");
    if (name == "Partial") {
        require(!observation.allocations && status.handlers == 1, "Unexpected constructor recovery");
    } else {
        require(observation.allocations == 1 && observation.views == 2 && observation.target.address,
                "Lost original clone sites");
        require(status.gc_polls == (name == "Numeric" ? 0u : observation.boundary ? 2u : 1u) &&
                observation.polls == status.gc_polls, "Unexpected barrier batch count");
        if (observation.boundary) require(observation.source_retired, "Source survived caller collection");
    }
    vm::CallStack empty(1, 1);
    vm::ManagedValues inactive(empty, heap.heap());
    heap.collect(state, inactive);
    require(!heap.heap().live_objects(), "Objects retained after return");
}

void denials(types::InstantiationTable& table, types::LayoutTable& layouts) {
    vm::ManagedHeap heap(table, layouts);
    const auto array = table.szarray(table.primitive(8));
    const auto source = heap.allocate(array, 3);
    const auto short_array = heap.allocate(array, 2);
    const auto different = heap.allocate(table.szarray(table.primitive(9)), 3);
    const auto target = heap.allocate_clone_shell(source);
    heap.require_clone_pair(source, target);
    for (const auto wrong : {source, short_array, different}) {
        reject(Error::InternalError, [&] { heap.require_clone_pair(source, wrong); });
    }
    const auto empty_string = heap.empty_string();
    const auto building = heap.begin_string(2);
    const auto before = heap.heap().live_objects();
    for (const auto text : {empty_string, building}) {
        reject(Error::Unsupported, [&] { (void)heap.allocate_clone_shell(text); });
    }
    require(heap.heap().live_objects() == before, "Rejected clone allocated a shell");
    vm::StaticState state;
    vm::CallStack empty(1, 1);
    vm::ManagedValues inactive(empty, heap.heap());
    heap.collect(state, inactive);
    reject(Error::StaleHandle, [&] { (void)heap.allocate_clone_shell(source); });
    for (const auto name : {"NeedsFinalizer", "NeedsWeak"}) {
        const auto token = table.scope().image(0).resolve_i32("Unrelated.Ownership", name, "i32(i32)");
        try {
            (void)prepare::plan_managed(table, table.entry({0, token}));
            require(false, "Missing lifecycle dependency accepted");
        } catch (const Failure& f) {
            std::printf("%s denied %u %08x IL_%04x %s\n", name,
                        static_cast<Index>(f.code), f.token, f.il_offset, f.reason);
            require(f.code == Error::Unsupported && !f.steps && f.token == token &&
                    f.il_offset != unknown_offset, "Expected preparation denial at the request");
        }
    }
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
        const loader::FrameworkInput threading(Input(fx / "System.Threading.dll").bytes(), "win-x64");
        const types::BindingScope scope({&image, &core.image(), &runtime.image(), &collections.image(), &threading.image()},
                                        {&core, &runtime, &collections, &threading});
        types::InstantiationTable table(scope);
        types::LayoutTable layouts(table);
        std::ifstream oracle(argv[3]);
        std::string name;
        std::int32_t input, expected;
        const char* names[] = {"Graph", "Numeric", "Boundary", "Partial"};
        Index count = 0;
        while (oracle >> name >> input >> expected) {
            require(count < 8 && name == names[count / 2] && input == ((count % 2) ? -4 : 17),
                    "Unexpected reference order or input");
            sample(table, layouts, name, input, expected);
            if (name == "Boundary") sample(table, layouts, name, input, expected, true);
            ++count;
        }
        require(oracle.eof() && count == 8, "incomplete clone differential");
        denials(table, layouts);
    } catch (const Failure& f) {
        std::fprintf(stderr, "%s at %08x IL_%04x\n", f.reason, f.token, f.il_offset);
        return 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
    return 0;
}


