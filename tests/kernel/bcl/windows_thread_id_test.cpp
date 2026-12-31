#include "bcl/net10/managed_services.h"
#include "bcl/net10/service_catalog.h"
#include "loader/framework_input.h"
#include "pal/windows_thread_id.h"
#include "prepare/managed_plan.h"
#include "vm/call_stack.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"
#include "vm/thread_identity.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <vector>

#if defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__)) && !defined(__EMSCRIPTEN__)
#include <windows.h>
#endif

namespace {
using namespace novaclr;
using namespace novaclr::bcl::net10;
using Id = std::uint32_t;

#define CHECK(condition) do { if (!(condition)) throw __LINE__; } while (false)

struct Input {
    std::vector<std::uint8_t> bytes;
    explicit Input(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary);
        CHECK(file.good());
        bytes.assign(std::istreambuf_iterator<char>(file), {});
        CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
    }
    Bytes view() const { return {bytes.data(), static_cast<Id>(bytes.size())}; }
};

template<class Action>
void reject(Error error, Action action) {
    try {
        action();
    } catch (const Failure& f) {
        CHECK(f.code == error && !f.steps);
        return;
    }
    throw __LINE__;
}

void verify_clock(const types::BindingScope& scope) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    const auto method = table.entry({1, 0x06000589});
    const types::Definition query{1, 0x06000099};
    reject(Error::Unsupported, [&] { (void)classify_service(scope, query); });
    reject(Error::Unsupported, [&] { (void)classify_service_at(scope, {0, 0x06000001}, query); });
    reject(Error::Unsupported, [&] { (void)classify_service(scope, query, {Service::WindowsTickCount64}); });
    if (!pal::windows_tick_count64_available) {
        reject(Error::Unsupported, [&] { (void)prepare::plan_managed(table, method); });
        reject(Error::Unsupported, [] { (void)pal::windows_tick_count64(); });
        return;
    }

    const auto plan = prepare::plan_managed(table, method);
    CHECK(plan.methods.size() == 1);
    const auto& code = plan.methods.front().checked;
    const ir::ManagedSite* import = nullptr;
    for (const auto& site : code.sites) {
        if (site.binding.service != static_cast<Id>(Service::WindowsTickCount64)) continue;
        CHECK(!import && site.op == ir::ManagedOp::Call && !site.count);
        CHECK(table.method(site.binding.symbol).definition == query);
        CHECK(site.result.kind == ir::Kind::I64 && table.type(site.result.type).element == 0x0b);
        import = &site;
    }
    CHECK(import);
    validate_restricted_site(table, method, *import);
    auto wrong = *import;
    ++wrong.il_offset;
    reject(Error::Unsupported, [&] { validate_restricted_site(table, method, wrong); });
    wrong = *import;
    wrong.binding.service = static_cast<Id>(Service::WindowsThreadId);
    reject(Error::Unsupported, [&] { validate_restricted_site(table, method, wrong); });
    wrong = *import;
    wrong.binding.value.type = table.primitive(0x0a);
    wrong.result = wrong.binding.value;
    reject(Error::Unsupported, [&] { validate_restricted_site(table, method, wrong); });

    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack{2, code.slot_count};
    stack.enter({method, table.method(method).definition.token, code.slot_count, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();
#if defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__)) && !defined(__EMSCRIPTEN__)
    const auto before = ::GetTickCount64();
    execute_service(*import, values, heap, layouts);
    const auto ticks = values.load_bits(import->destination);
    CHECK(before <= ticks && ticks <= ::GetTickCount64());
#endif
    reject(Error::InternalError, [&] { execute_service(wrong, values, heap, layouts); });
}

void run(const types::BindingScope& scope) {
    verify_clock(scope);
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    const auto method = table.entry({1, 0x06004068});
    const types::Definition query{1, 0x06000098};
    reject(Error::Unsupported, [&] { (void)classify_service(scope, query); });
    reject(Error::Unsupported, [&] {
        (void)classify_service_at(scope, {0, 0x06000001}, query);
    });
    reject(Error::Unsupported, [&] {
        (void)classify_service(scope, query, {Service::WindowsThreadId});
    });
    if (!pal::windows_thread_id_available) {
        reject(Error::Unsupported, [&] { (void)prepare::plan_managed(table, method); });
        reject(Error::Unsupported, [] { (void)pal::windows_thread_id(); });
        return;
    }
    const auto& shape = layouts.stack(table.method(table.entry({1, 0x06004024})).result);
    CHECK(shape.layout.reference_offsets().size() == 1 && shape.borrow_offsets.empty());
    const auto plan = prepare::plan_managed(table, method);
    CHECK(plan.methods.size() == 1 && plan.fields.size() == 1);
    const auto& field = plan.fields.front();
    CHECK(field.thread_static && !field.reference && field.owner == table.method(method).owner);
    const auto& code = plan.methods.front().checked;
    const ir::ManagedSite* import = nullptr;
    for (const auto& site : code.sites) {
        if (site.binding.service != static_cast<Id>(Service::WindowsThreadId)) continue;
        CHECK(!import && site.op == ir::ManagedOp::Call && site.count == 0);
        CHECK(table.method(site.binding.symbol).definition == query);
        import = &site;
    }
    CHECK(import);
    validate_restricted_site(table, method, *import);
    auto forged = *import;
    ++forged.il_offset;
    reject(Error::Unsupported, [&] { validate_restricted_site(table, method, forged); });
    forged = *import;
    forged.binding.host_callback = true;
    reject(Error::Unsupported, [&] { validate_restricted_site(table, method, forged); });

    // Run the actual prepared import. This is not a host invocation of
    // the containing instance method, whose receiver is a managed byref.
    vm::ManagedHeap heap(table, layouts);
    vm::CallStack stack{2, code.slot_count};
    stack.enter({method, table.method(method).definition.token, code.slot_count, 0}, nullptr, 0);
    vm::ManagedValues values(stack, heap.heap());
    values.push();
    execute_service(*import, values, heap, layouts);
    const auto native = values.load_bits(import->destination);
    CHECK(native == pal::windows_thread_id());
#if defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__)) && !defined(__EMSCRIPTEN__)
    CHECK(native == ::GetCurrentThreadId());
#endif

    vm::StaticState state;
    for (const auto& item : plan.types) {
        state.prepare_type(item.id, item.module, item.initializer, item.before_field_init);
    }
    state.prepare_field(field.id, field.owner, field.thread_static);
    CHECK(!state.begin(field.owner, vm::StaticTrigger::Field).method);
    CHECK(!state.load(field.owner, field.id));
    state.store(field.owner, field.id, static_cast<Id>(native));
    const auto owner = vm::current_thread_identity();
    auto other = std::async(std::launch::async, [&] {
        CHECK(vm::current_thread_identity() != owner);
        CHECK(pal::windows_thread_id() != native);
        reject(Error::WrongState, [&] { (void)state.load(field.owner, field.id); });
        reject(Error::WrongState, [&] { state.store(field.owner, field.id, 0); });
    });
    other.get();
    CHECK(state.load(field.owner, field.id) == native);
    std::puts("Prepared Windows ID import, one thread-static slot, second owner rejected, Scope refs=1 borrows=0");
}
}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 3);
        const std::filesystem::path framework(argv[2]);
        const metadata::CliImage user(Input(argv[1]).view());
        const loader::FrameworkInput core(Input(framework / "System.Private.CoreLib.dll").view(), "win-x64");
        const loader::FrameworkInput runtime(Input(framework / "System.Runtime.dll").view(), "win-x64");
        run(types::BindingScope({&user, &core.image(), &runtime.image()}, {&core, &runtime}));
        return 0;
    } catch (const Failure& f) {
        std::fprintf(stderr, "%s %08x IL_%04x\n", f.reason, f.token, f.il_offset);
    } catch (int line) {
        std::fprintf(stderr, "thread ID failure at %d\n", line);
    }
    return 1;
}
