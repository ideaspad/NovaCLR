#include "batch_audit.h"

#include "bcl/net10/service_catalog.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace novaclr;
using Index = std::uint32_t;
using bcl::net10::Service;
using gc::ObjectRef;

void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

struct Input {
    std::vector<std::uint8_t> data;
    explicit Input(const std::filesystem::path& path) {
        std::ifstream stream(path, std::ios::binary | std::ios::ate);
        const std::streamoff size = stream.tellg();
        require(size > 0 && size <= UINT32_MAX, "Invalid assembly");
        data.resize(static_cast<std::size_t>(size));
        stream.seekg(0);
        stream.read(reinterpret_cast<char*>(data.data()), size);
        require(stream.good(), "Cannot read assembly");
    }
    Bytes bytes() const { return {data.data(), static_cast<Index>(data.size())}; }
};

// Observed ids do not become GC roots. The observed heap must remain
// correct using only the current plan's stop maps and VM-owned references.
struct Audit {
    const runtime::CallProgram& program;
    vm::ManagedHeap& heap;
    vm::StaticState& state;
    const std::string& name;
    bool odd;
    Index clear = 0, numeric = 0, keep = 0;
    Index explicit_calls = 0, keeps = 0;
    Index clear_entries = 0, numeric_entries = 0;
    ObjectRef owner{}, token{};
    transit::BatchAudit batch;
    std::vector<Index> stores;
    std::optional<vm::ManagedAddress> first;

    Audit(const runtime::CallProgram& calls, vm::ManagedHeap& objects, vm::StaticState& data,
          const std::string& entry, std::int32_t input, const prepare::CallPlan& plan, bool stress)
        : program(calls), heap(objects), state(data), name(entry), odd((input & 1) != 0),
          batch(objects.heap(), entry, stress) {
        for (const auto& method : plan.methods) {
            if (method.definition.image != 1) continue;
            const auto& core = plan.instances->scope().image(1);
            const auto callee = core.method(method.definition.token).name;
            if (callee == "ClearWithReferences") clear = method.id;
            if (callee == "ClearWithoutReferences") numeric = method.id;
            if (callee == "KeepAlive") keep = method.id;
        }
    }

    static void enter(void* user, Index id, Index pc, Index) noexcept {
        auto& self = *static_cast<Audit*>(user);
        if (pc != 0) return;
        if (id == self.clear) ++self.clear_entries;
        if (id == self.numeric) ++self.numeric_entries;
        if (id == self.keep) ++self.keeps;
    }

    static void stop(void* user, const runtime::ManagedStop& pos, gc::CollectionStats* stats) {
        auto& self = *static_cast<Audit*>(user);
        if (!stats) {
            for (const auto& site : self.program.method(pos.method).code.sites) {
                if (site.il_offset == pos.il_offset) {
                    self.before(pos, site);
                    return;
                }
            }
            throw std::runtime_error("Missing managed site");
        }
        std::vector<ObjectRef> extra;
        if (pos.temporary.address) extra.push_back(pos.temporary);
        pos.exceptions.visit_roots([&](std::uintptr_t p, std::uint64_t epoch) {
            extra.push_back({p, epoch});
        });
        *stats = self.heap.collect(self.state, pos.values, extra.data(), extra.size());
        self.batch.collected(*stats);
        if (self.name == "Numeric") require(!stats->references_scanned, "Data reported GC roots");
    }

    void before(const runtime::ManagedStop& pos, const ir::ManagedSite& site) {
        if (pos.method == clear && site.op == ir::ManagedOp::StoreIndirect) {
            const auto current = pos.values.address(site.source);
            if (!first) first = pos.values.address(0);
            const auto offset = first->byte_offset(current);
            require(current.only_zero() && current.owner() == first->owner() && offset % 8 == 0 &&
                    offset < first->size_bytes() && !pos.values.load_bits(site.source + 1),
                    "Expected a complete zero store to the original window");
            stores.push_back(static_cast<Index>(offset / 8));
        }
        const auto service = static_cast<Service>(site.binding.service);
        batch.before(service, pos.values, site.source);
        if (service == Service::Collect) {
            ++explicit_calls;
            if (name == "Lifetime") check_lifetime(pos.values);
        }
        if (name == "Lifetime" && site.op == ir::ManagedOp::Call && keep && site.binding.symbol == keep) {
            require(odd && token.address && pos.values.reference(site.source) == token,
                    "KeepAlive used the wrong branch or object");
        }
    }

    void check_lifetime(const vm::ManagedValues& values) {
        auto& raw = heap.heap();
        bool have_array = false, have_token = false;
        values.visit_roots([&](std::uintptr_t address, std::uint64_t epoch) {
            const ObjectRef ref{address, epoch};
            if (raw.type(ref).shape == gc::HeapShape::Array && raw.length(ref) == 3) {
                if (!owner.address) owner = ref;
                if (ref == owner) have_array = true;
            } else if (raw.type(ref).shape == gc::HeapShape::Object) {
                if (!token.address) token = ref;
                if (ref == token) have_token = true;
            }
        });
        require(have_array && (!odd || explicit_calls > 2 || have_token),
                "Lost a required KeepAlive argument or element owner");
    }

    void finish(const runtime::CallStatus& status) const {
        batch.finish();
        require(status.gc_polls == batch.polls() && status.collection_calls == explicit_calls,
                "Missing runtime observation");
        if (name == "Lifetime") {
            require(keeps == static_cast<Index>(odd) && explicit_calls == 3, "Wrong lifetime calls");
        } else if (batch.active()) {
            require(explicit_calls == 1, "Wrong copy collection total");
        } else if (name == "Numeric") {
            require(!clear_entries && numeric_entries == 1 && stores.empty(), "Wrong numeric path");
        } else {
            std::vector<Index> expected;
            if (name == "Four") expected = {2, 3, 1, 2, 1, 3, 0};
            else if (name == "Eight") expected = {7, 6, 5, 4, 3, 2, 1, 0};
            else if (name == "Ten") expected = {9, 8, 7, 6, 5, 4, 3, 2, 1, 1, 0};
            else if (name == "RecursiveFields") expected = {8, 7, 6, 5, 4, 3, 2, 1, 0};
            else require(name == "Empty", "Unknown case");
            require(clear_entries == 1 && !numeric_entries && stores == expected, "Wrong managed zero order");
        }
    }
};

void sample(const types::BindingScope& scope, const std::string& name,
            std::int32_t input, std::int32_t expected, bool stress) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    const auto token = scope.image(0).resolve_i32("Transit.Cases", name, "i32(i32)");
    const auto plan = prepare::plan_managed(table, table.entry({0, token}));
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, stress};
    runtime::CallStatus status;
    const auto program = runtime::compile_calls(plan, state);
    Audit audit(program, heap, state, name, input, plan, stress);
    interp::Execution execution{100000};
    execution.method_trace = Audit::enter;
    execution.user = &audit;
    runtime::CallLimits limits{};
    limits.stack_context = &audit;
    limits.managed_stop = Audit::stop;
    const auto actual = runtime::invoke_calls(program, state, &input, 1, execution, limits, &status, &services);
    std::printf("%s %d stress=%d result=%d steps=%llu polls=%u checked=%u collections=%llu explicit=%u keep=%u stores=%zu\n",
                name.c_str(), input, stress, actual, static_cast<unsigned long long>(execution.executed),
                audit.batch.polls(), audit.batch.checked_collections(),
                static_cast<unsigned long long>(status.stress_collections), audit.explicit_calls,
                audit.keeps, audit.stores.size());
    require(actual == expected && (status.stress_collections != 0) == stress, "Wrong result or GC policy");
    audit.finish(status);
    vm::CallStack empty(1, 1);
    vm::ManagedValues inactive(empty, heap.heap());
    heap.collect(state, inactive);
    require(!heap.heap().live_objects(), "Unexpected roots after request");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 4, "Expected DLL, runtime and oracle");
        const metadata::CliImage image(Input(argv[1]).bytes());
        const std::filesystem::path fx(argv[2]);
        const loader::FrameworkInput core(Input(fx / "System.Private.CoreLib.dll").bytes(), "win-x64");
        const loader::FrameworkInput runtime(Input(fx / "System.Runtime.dll").bytes(), "win-x64");
        const loader::FrameworkInput collections(Input(fx / "System.Collections.dll").bytes(), "win-x64");
        const loader::FrameworkInput memory(Input(fx / "System.Memory.dll").bytes(), "win-x64");
        const loader::FrameworkInput threads(Input(fx / "System.Threading.dll").bytes(), "win-x64");
        const types::BindingScope scope({&image, &core.image(), &runtime.image(), &collections.image(),
                                         &memory.image(), &threads.image()},
                                        {&core, &runtime, &collections, &memory, &threads});
        std::ifstream oracle(argv[3]);
        std::string name;
        std::int32_t input, expected;
        int failures = 0;
        for (const int x : {17, -4}) {
            for (const auto* method : {"Four", "Eight", "Ten", "Numeric", "RecursiveFields", "Empty",
                                       "Left", "Right", "SplitLeft", "SplitRight", "PureLeft", "PureRight",
                                       "Lifetime"}) {
                require((oracle >> name >> input >> expected) && name == method && input == x,
                        "Incomplete or changed oracle");
                for (const bool stress : {false, true}) {
                    try {
                        sample(scope, name, input, expected, stress);
                    } catch (const Failure& f) {
                        std::fprintf(stderr, "%s %d stress=%d failed %s %08x IL_%04x steps=%llu\n",
                                     method, x, stress, f.reason, f.token, f.il_offset,
                                     static_cast<unsigned long long>(f.steps));
                        ++failures;
                    } catch (const std::exception& e) {
                        std::fprintf(stderr, "%s %d stress=%d %s\n", method, x, stress, e.what());
                        ++failures;
                    }
                }
            }
        }
        require(!(oracle >> name) && oracle.eof(), "Unexpected oracle rows");
        return failures ? 1 : 0;
    } catch (const Failure& f) {
        std::fprintf(stderr, "%s at %08x IL_%04x\n", f.reason, f.token, f.il_offset);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    return 1;
}
