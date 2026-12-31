#include "bcl/net10/atomic_view.h"
#include "bcl/net10/service_catalog.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::bcl::net10;
using Id = std::uint32_t;
using Buffer = std::vector<std::uint8_t>;

#define CHECK(condition) do { if (!(condition)) throw __LINE__; } while (false)

Buffer read(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    CHECK(input.good());
    return Buffer(std::istreambuf_iterator<char>(input), {});
}

Bytes view(const Buffer& bytes) {
    CHECK(bytes.size() < UINT32_MAX);
    return {bytes.data(), static_cast<Id>(bytes.size())};
}

template<class Action>
void unsupported(Action action) {
    try {
        action();
    } catch (const Failure& error) {
        if (error.code == Error::Unsupported && error.steps == 0) return;
        throw;
    }
    throw __LINE__;
}

struct Site {
    Id token, offset, expected;
    Id method = 0, calls = 0;
};

void trace(void* context, Id method, Id, Id offset) noexcept {
    for (auto& record : *static_cast<std::vector<Site>*>(context)) {
        if (record.method == method && offset == record.offset) ++record.calls;
    }
}

void run(const metadata::CliImage& user, const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto entry = [&](const char* name) {
        return table.entry({0, user.resolve_i32("Nova.Tests.MemoryCases", name, "i32(i32)")});
    };
    const auto call = [&](const char* name, std::int32_t input, std::int32_t expected,
                          std::vector<Site> sites = {}) {
        const auto plan = prepare::plan_managed(table, entry(name));
        for (const auto& method : plan.methods) {
            if (method.definition.image != 1) continue;
            for (auto& site : sites) {
                if (site.token == method.definition.token) site.method = method.id;
            }
        }
        const auto program = runtime::compile_calls(plan, state);
        runtime::CallStatus status{};
        interp::Execution execution{100000};
        execution.method_trace = trace;
        execution.user = &sites;
        const auto result = runtime::invoke_calls(program, state, &input, 1, execution, {}, &status, &services);
        std::printf("%s(%d)=%d, stress=%llu\n", name, input, result, status.stress_collections);
        CHECK(result == expected && status.stress_collections);
        for (const auto& site : sites) {
            std::printf("  %08x IL_%04x hits=%u\n", site.token, site.offset, site.calls);
            CHECK(site.method && site.calls == site.expected);
        }
        return status;
    };
    CHECK(classify_service(scope, {1, 0x060042c9}) == Service::Managed);
    CHECK(classify_service(scope, {1, 0x06003dff}) == Service::Managed);
    CHECK(classify_service_at(scope, {1, 0x06003dff}, {1, 0x06003e00}) == Service::CompareExchangeObject);
    unsupported([&] { classify_service_at(scope, {1, 0x06003dfb}, {1, 0x06003e00}); });
    unsupported([&] { classify_service(scope, {1, 0x06003e00}, {Service::CompareExchangeObject}); });
    unsupported([&] { classify_service_at(scope, {0, 0x06000001}, {1, 0x06008380}); });
    // An actual closed local query has no write or reinterpretation capability.
    call("Unapproved", 23, 0);
    const auto local = prepare::plan_managed(table, entry("Unapproved"));
    bool verified = false;
    for (const auto& method : local.methods) {
        for (auto site : method.checked.sites) {
            if (site.binding.service != static_cast<Id>(Service::IsNullLocation)) continue;
            validate_restricted_site(table, method.id, site);
            const auto unrelated = entry("Replace");
            unsupported([&] { validate_restricted_site(table, unrelated, site); });
            ++site.il_offset;
            unsupported([&] { validate_restricted_site(table, method.id, site); });
            verified = true;
        }
    }
    CHECK(verified);
    unsupported([&] { (void)prepare::plan_managed(table, entry("ForgedView")); });
    auto altered = prepare::plan_managed(table, entry("CompareCells"));
    Id changed = 0;
    for (auto& method : altered.methods) {
        bool widened = false;
        for (auto& site : method.checked.sites) {
            const auto refuse = [&] {
                vm::StaticState fresh;
                unsupported([&] { (void)runtime::compile_calls(altered, fresh); });
                CHECK(!fresh.retained_bytes());
                ++changed;
            };
            if (widened && site.op == ir::ManagedOp::Call && !site.binding.service) {
                const auto symbol = site.binding.symbol;
                site.binding.symbol = method.id;
                refuse();
                site.binding.symbol = symbol;
            }
            if (site.binding.service != static_cast<Id>(Service::AtomicReferenceView)) continue;
            widened = !widened;
            // Both the argument address and the old result need an owner.
            const auto saved = site;
            // A matching pair of forged site/instruction offsets is still
            // not a call at the original MethodSpec in the input IL.
            auto& code = method.checked;
            const auto instruction = std::find_if(code.instructions.begin(), code.instructions.end(),
                [&](const ir::Instruction& ins) {
                    return ins.op == ir::Op::Managed && &code.sites.at(ins.y) == &site;
                });
            CHECK(instruction != code.instructions.end());
            ++site.il_offset;
            ++instruction->il_offset;
            unsupported([&] { validate_atomic_views(table, method.id, code); });
            --instruction->il_offset;
            site = saved;
            const auto address = std::find_if(site.roots.begin(), site.roots.end(),
                [&](const ir::Root& root) { return root.slot == site.source; });
            CHECK(address != site.roots.end());
            site.roots.erase(address);
            refuse();
            site = saved;
            site.binding.parameters[0].readonly_byref = true;
            refuse();
            site = saved;
        }
    }
    CHECK(changed == 5);
    unsupported([&] { (void)prepare::plan_managed(table, entry("ForgedIntegerView")); });
    auto integer_plan = prepare::plan_managed(table, entry("Unsigned"));
    Id unsigned_views = 0;
    for (auto& method : integer_plan.methods) {
        for (auto& site : method.checked.sites) {
            if (site.binding.service != static_cast<Id>(Service::AtomicIntegerView)) continue;
            ++unsigned_views;
            const auto saved = site;
            site.binding.parameters[0].readonly_byref = true;
            unsupported([&] { validate_atomic_views(table, method.id, method.checked); });
            site = saved;
            const auto consumer = std::find_if(method.checked.sites.begin(), method.checked.sites.end(),
                [&](const auto& candidate) {
                    return candidate.op == ir::ManagedOp::Call && candidate.il_offset > site.il_offset;
                });
            CHECK(consumer != method.checked.sites.end());
            const auto target = consumer->binding.symbol;
            consumer->binding.symbol = method.id;
            unsupported([&] { validate_atomic_views(table, method.id, method.checked); });
            consumer->binding.symbol = target;
        }
    }
    CHECK(unsigned_views == 4);
    call("Unsigned", INT32_MIN, INT32_MIN);
    call("UnsignedWide", 17, 17);

    CHECK(call("CompareCells", 47, 47, {{0x06003dff, 16, 2}}).wrote_heap);
    CHECK(!call("Mismatch", 69, 69, {{0x06003dff, 16, 1}}).wrote_heap);
    CHECK(call("ReturnOld", -57, -57, {{0x06003dfb, 15, 1}}).collection_calls == 1);
    call("VolatileField", 37, 37);
    call("Ordered", -41, -41, {{0x060042c9, 11, 1}, {0x060042ca, 7, 1}});
    call("OrderedWide", INT32_MIN, INT32_MIN, {{0x060042cb, 11, 1}, {0x060042cc, 8, 1}});
    CHECK(call("OrderedObject", 41, 41, {{0x060042db, 11, 1}, {0x060042dc, 12, 2}}).collection_calls == 1);
    CHECK(call("Replace", 37, 1).wrote_heap);
    call("ReplaceWide", -7, -7);
    call("Count", INT32_MAX, INT32_MIN + 6, {{0x06003e01, 2, 1}, {0x06003e01, 8, 1}});
    const auto refs = call("Objects", 91, 91, {{0x06003dff, 16, 2}, {0x06003dfb, 15, 1}});
    CHECK(refs.collection_calls == 1 && refs.wrote_heap);
}
}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 3 || argc == 4);
        const metadata::CliImage user(view(read(argv[1])));
        const std::filesystem::path framework(argv[2]);
        const loader::FrameworkInput core(view(read(framework / "System.Private.CoreLib.dll")), "win-x64");
        const loader::FrameworkInput facade(view(read(framework / "System.Runtime.dll")), "win-x64");
        if (argc == 4) {
            const loader::FrameworkInput threading(view(read(argv[3])), "win-x64");
            run(user, types::BindingScope({&user, &core.image(), &facade.image(), &threading.image()},
                                          {&core, &facade, &threading}));
        } else {
            run(user, types::BindingScope({&user, &core.image(), &facade.image()}, {&core, &facade}));
        }
        std::puts("Memory IL OK");
        return 0;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s token %08x IL %08x\n", error.reason, error.token, error.il_offset);
    } catch (int line) {
        std::fprintf(stderr, "Memory IL check failed at %d\n", line);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
