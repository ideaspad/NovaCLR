// Independent invocation test. The input list is assembled in the VM,
// while handlers, captures, exceptional cleanup and callers run real IL.
#include "bcl/net10/delegate_service.h"
#include "bcl/net10/delegate_view.h"
#include "loader/framework_input.h"
#include "interp/slot_machine.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/delegate_object.h"
#include "vm/static_state.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;

void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

template<class Action>
void rejected(Error expected, Action action) {
    try { action(); }
    catch (const Failure& failure) {
        if (failure.code == expected) return;
        throw;
    }
    throw std::runtime_error("Missing rejection");
}

std::vector<std::uint8_t> load(const char* path) {
    std::ifstream in(path, std::ios::binary);
    require(in.good(), "File missing");
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

Bytes view(const std::vector<std::uint8_t>& data) {
    require(data.size() <= UINT32_MAX, "File too large");
    return {data.data(), static_cast<std::uint32_t>(data.size())};
}

void run(const types::BindingScope& scope, bool stress, bool combine) {
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, stress};
    const auto& user = scope.image(0);
    const auto type = [&](std::string_view name) {
        return table.bind_type_in(table.module_type(0), scope.find_type(0, "Signals", name).token);
    };
    const auto owner = type("Pipeline");
    const auto multicast = table.core_type("MulticastDelegate");
    const auto& core = scope.image(*scope.core_library());
    types::MethodId combine_impl = 0;
    for (std::uint32_t row = 1; row <= core.tables().rows(6); ++row) {
        const auto info = core.method(0x06000000u | row);
        if (info.owner == table.type(multicast).definition.token && info.name == "CombineImpl") {
            combine_impl = table.declared_method(multicast, info.token);
            break;
        }
    }
    require(combine_impl != 0, "Missing actual combine implementation");
    const auto user_method = table.entry({0, user.resolve_i32("Signals.Pipeline", "Combine", "i32(i32)")});
    types::InstantiationTable second_domain(scope);
    types::LayoutTable foreign(second_domain);
    unsigned reads = 0;
    for (auto id : table.instance_fields(multicast)) {
        require(types::reads_invocation_storage(table, layouts, combine_impl, id), "Missing list storage");
        require(!types::reads_invocation_storage(table, foreign, combine_impl, id), "Foreign layout accepted");
        require(!types::reads_invocation_storage(table, layouts, user_method, id), "User read of private storage");
        ++reads;
    }
    require(reads == 2, "Unexpected multicast field set");
    for (auto id : table.instance_fields(table.core_type("Delegate"))) {
        require(!types::reads_invocation_storage(table, layouts, combine_impl, id), "Exposed delegate payload");
    }
    const auto field = [&](std::string_view name) {
        const auto& rows = user.tables();
        for (const auto id : table.static_fields(owner)) {
            if (rows.string(rows.column(table.field(id).definition.token, 1)) == name) return id;
        }
        throw std::runtime_error("Missing static");
    };
    const auto build = [&](const char* name) {
        const auto method = table.entry({0, user.resolve_i32("Signals.Pipeline", name, "i32(i32)")});
        const auto plan = prepare::plan_managed(table, method, {}, heap.delegate_targets());
        return runtime::compile_calls(plan, state);
    };
    const auto invoke = [&](const runtime::CallProgram& program, const char* name, std::int32_t input) {
        runtime::CallStatus status{};
        interp::Execution execution{1000000};
        const auto result = runtime::invoke_calls(program, state, &input, 1, execution, {}, &status, &services);
        require(!status.faulted && status.interpreted_entries && !status.compiled_entries, "Unexpected path");
        if (std::string_view(name) == "Combine") {
            require(status.interpreted_entries >= 12 && status.collection_calls == 4 && !status.handlers,
                    "Skipped original delegate allocation, comparison or handler");
            require(!stress || status.stress_collections, "No delegate stress collection");
        }
        if (std::string_view(name) == "Invoke") {
            require(status.handlers == (input < 0 ? 1u : 0u), "Wrong handler count");
            require(status.collection_calls == (input < 0 ? 3u : 4u), "Skipped or replayed a handler");
            require(!stress || status.stress_collections, "Missed collection");
        }
        if (std::string_view(name) == "EditCall") {
            require(status.handlers == (input < 0 ? 1u : 0u), "Wrong alias handler count");
            require(status.collection_calls == (input < 0 ? 2u : 3u), "Lost a ref alias or replayed a write");
        }
        if (std::string_view(name) != "Save" && std::string_view(name) != "BindEdits") {
            std::printf("%s,%d,%d\n", name, input, result);
        }
    };
    if (combine) {
        const auto plan = prepare::plan_managed(table, user_method, {}, heap.delegate_targets());
        using namespace bcl::net10;
        std::set<Service> services_seen;
        std::uint32_t checked_fields = 0;
        for (const auto& method : plan.methods) {
            for (const auto& site : method.checked.sites) {
                const auto service = static_cast<Service>(site.binding.service);
                if (delegate_service(service)) {
                    services_seen.insert(service);
                    require(DelegateView::available(table, method.id, site), "Wrong delegate proof");
                    const auto reject = [&](const ir::ManagedSite& altered) {
                        rejected(Error::Unsupported, [&] { validate_restricted_site(table, method.id, altered); });
                    };
                    auto altered = site;
                    altered.il_offset++;
                    reject(altered);
                    altered = site;
                    altered.binding.parameters.front().kind = ir::Kind::NativeInt;
                    reject(altered);
                    altered = site;
                    altered.binding.writes_receiver = true;
                    reject(altered);
                    altered = site;
                    altered.roots.clear();
                    reject(altered);
                    altered = site;
                    altered.roots.push_back({site.source, site.binding.parameters.front()});
                    reject(altered);
                    altered = site;
                    altered.binding.symbol = 0;
                    reject(altered);
                    require(!DelegateView::available(table, user_method, site), "User became a service consumer");
                    continue;
                }
                if (site.op != ir::ManagedOp::StoreField ||
                    !types::is_delegate_storage_owner(table, table.field(site.binding.symbol).owner)) continue;
                ++checked_fields;
                const auto reject = [&](const auto& change) {
                    auto copy = method.checked;
                    change(copy.sites[static_cast<std::size_t>(&site - method.checked.sites.data())]);
                    rejected(Error::Unsupported, [&] { validate_delegate_views(table, method.id, copy); });
                };
                reject([](auto& item) { item.op = ir::ManagedOp::FieldAddress; });
                reject([](auto& item) { item.binding.symbol = 0; });
                reject([](auto& item) { item.roots.clear(); });
                reject([](auto& item) { item.binding.writes_receiver = true; });
            }
        }
        require(services_seen.size() == 6 && checked_fields == 7, "Missing original private operations");
        invoke(runtime::compile_calls(plan, state), "Combine", 4);
        return;
    }
    for (const auto arg : {0, 5, -2}) {
        invoke(build("Bound"), "Bound", arg);
        invoke(build("Variance"), "Variance", arg);
    }
    const auto open = type("OpenStep");
    const auto unbound = heap.allocate(open);
    const auto counter = type("Counter");
    types::MethodId add = 0;
    for (std::uint32_t row = 1; row <= user.tables().rows(6); ++row) {
        const auto info = user.method(0x06000000u | row);
        if (info.owner == table.type(counter).definition.token && info.name == "Add") {
            add = table.declared_method(counter, info.token);
        }
    }
    require(add != 0, "Missing target");
    vm::initialize_delegate(heap, unbound, {}, add);
    require(vm::read_delegate(heap, unbound, open).kind == types::DelegateBinding::OpenInstance, "Open receiver");
    auto open_call = build("OpenCall");
    require(!state.begin(owner, vm::StaticTrigger::Field).method, "Unexpected initializer");
    state.store_reference(owner, field("Open"), unbound);
    invoke(open_call, "OpenCall", 8);
    invoke(build("Save"), "Save", 10);
    const auto first = state.load_reference(owner, field("First"));
    const auto second = state.load_reference(owner, field("Second"));
    const auto step = type("Step");
    const auto entries = vm::delegate_entries(heap, first);
    const auto same = vm::delegate_entries(heap, second);
    const auto other = vm::delegate_entries(heap, unbound);
    require(entries.invoke == same.invoke && entries.multicast == same.multicast &&
            entries.invoke != other.invoke && entries.multicast != other.multicast &&
            entries.invoke != entries.multicast, "Missing exact Invoke identity");
    const auto combined = vm::allocate_delegate_like(heap, first);
    require(heap.type_id(combined) == step && !(combined == first), "Wrong allocation");
    rejected(Error::WrongState, [&] { vm::delegate_entries(heap, combined); });
    rejected(Error::WrongState, [&] { vm::allocate_delegate_like(heap, combined); });
    rejected(Error::WrongState, [&] { vm::delegate_count(heap, combined, step); });
    const auto list = heap.allocate(table.szarray(table.primitive(0x1c)), 4);
    auto& memory = heap.heap();
    const auto stride = memory.layout(list).target().pointer_bytes;
    const auto& layout = heap.delegate_layout(step);
    require(memory.read_reference(second, layout.receiver_offset) == second, "Missing open static anchor");
    const auto read_slot = [&](gc::ObjectRef object, std::uint32_t offset) {
        std::uint64_t value = 0;
        std::memcpy(&value, memory.data(object).data + offset, stride);
        return value;
    };
    require(read_slot(first, layout.auxiliary_offset) == 0, "Closed target in wrong slot");
    require(read_slot(second, layout.auxiliary_offset) == vm::read_delegate(heap, second, step).target,
            "Missing open target");
    memory.write_reference(list, stride, first);
    memory.write_reference(list, 2 * stride, second);
    rejected(Error::BadImage, [&] { vm::initialize_multicast(heap, combined, list, 5); });
    rejected(Error::BadImage, [&] { vm::initialize_multicast(heap, combined, list, 3); });
    memory.write_reference(list, 3 * stride, unbound);
    rejected(Error::Unsupported, [&] { vm::initialize_multicast(heap, combined, list, 3); });
    memory.write_reference(list, 3 * stride, first);
    vm::initialize_multicast(heap, combined, list, 3);
    require(read_slot(combined, layout.method_offset) == entries.multicast &&
            read_slot(combined, layout.auxiliary_offset) == entries.invoke &&
            memory.read_reference(combined, layout.receiver_offset) == combined,
            "Wrong private multicast representation");
    memory.write_bytes(combined, layout.method_offset, &other.multicast, sizeof(other.multicast));
    rejected(Error::BadImage, [&] { vm::delegate_entries(heap, combined); });
    memory.write_bytes(combined, layout.method_offset, &entries.multicast, sizeof(entries.multicast));
    memory.write_bytes(combined, layout.auxiliary_offset, &other.invoke, sizeof(other.invoke));
    rejected(Error::BadImage, [&] { vm::delegate_entries(heap, combined); });
    memory.write_bytes(combined, layout.auxiliary_offset, &entries.invoke, sizeof(entries.invoke));
    memory.write_reference(combined, layout.receiver_offset, unbound);
    rejected(Error::BadImage, [&] { vm::delegate_entries(heap, combined); });
    memory.write_reference(combined, layout.receiver_offset, combined);
    require(vm::delegate_entries(heap, combined).invoke == entries.invoke, "Multicast identity changed");
    rejected(Error::WrongState, [&] { vm::initialize_multicast(heap, combined, list, 3); });
    rejected(Error::BadImage, [&] { vm::delegate_at(heap, combined, step, 3); });
    auto call = build("Invoke");
    state.store_reference(owner, field("Current"), combined);
    for (const auto input : {4, -1, 3}) invoke(call, "Invoke", input);

    invoke(build("BindEdits"), "BindEdits", 5);
    const auto before = state.load_reference(owner, field("Earlier"));
    const auto after = state.load_reference(owner, field("Later"));
    const auto updates = heap.allocate(type("Edit"));
    const auto edits = heap.allocate(table.szarray(table.primitive(0x1c)), 3);
    memory.write_reference(edits, stride, before);
    memory.write_reference(edits, 2 * stride, after);
    memory.write_reference(edits, 3 * stride, before);
    vm::initialize_multicast(heap, updates, edits, 3);
    const auto edit_call = build("EditCall");
    state.store_reference(owner, field("Updates"), updates);
    for (const auto input : {4, -1, 3}) invoke(edit_call, "EditCall", input);
}
}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 5, "Expected Signals.dll, CoreLib, System.Runtime and mode");
        const auto input = load(argv[1]);
        const auto framework = load(argv[2]);
        const metadata::CliImage image(view(input));
        const loader::FrameworkInput core(view(framework), "win-x64", loader::FrameworkRole::CoreLib);
        const auto facade = load(argv[3]);
        const loader::FrameworkInput system(view(facade), "win-x64");
        const types::BindingScope scope({&image, &core.image(), &system.image()}, {&core, &system});
        const auto mode = std::string_view(argv[4]);
        run(scope, mode == "stress" || mode == "combine-stress", mode == "combine" || mode == "combine-stress");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "image %u token %08x IL_%04x %s\n", failure.image_index, failure.token,
                     failure.il_offset, failure.reason);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    return 1;
}
