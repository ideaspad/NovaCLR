#include "bcl/net10/field_span.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace novaclr;
using U32 = std::uint32_t;
using Buffer = std::vector<std::uint8_t>;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Buffer read_file(const char* path) {
    std::ifstream input(path, std::ios::binary);
    check(input.good(), "missing input");
    return Buffer(std::istreambuf_iterator<char>(input), {});
}

Bytes view(const Buffer& input) {
    check(input.size() < UINT32_MAX, "oversized input");
    return {input.data(), static_cast<U32>(input.size())};
}

template<class Action>
void reject(Action action, Error code) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code != code || failure.steps) throw;
        return;
    }
    throw std::runtime_error("expected field-data rejection");
}

struct Trace {
    U32 endian_initializer = 0;
    U32 initializer_count = 0;
    U32 wrapper = 0;
    U32 count = 0;
    U32 offsets[24]{};
};

void trace(void* data, U32 method, U32, U32 il) noexcept {
    auto& record = *static_cast<Trace*>(data);
    if (method == record.endian_initializer) ++record.initializer_count;
    if (method == record.wrapper) {
        if (record.count < std::size(record.offsets)) record.offsets[record.count] = il;
        ++record.count;
    }
}

void test(const Buffer& file, const loader::FrameworkInput& core, const loader::FrameworkInput& facade) {
    const metadata::CliImage user(view(file));
    const types::BindingScope scope({&user, &core.image(), &facade.image()}, {&core, &facade});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto entry = [&](const char* name) {
        return table.entry({0, user.resolve_i32("Nova.Tests.FieldSpanCases", name, "i32(i32)")});
    };
    bool activated = false;
    const auto invoke = [&](const char* name, std::int32_t arg, std::int32_t expected, U32 calls) {
        const auto plan = prepare::plan_managed(table, entry(name));
        const auto program = runtime::compile_calls(plan, state);
        Trace record;
        record.endian_initializer = table.initializer(table.core_type("BitConverter"));
        check(record.endian_initializer != 0, "missing BitConverter initializer");
        for (const auto& method : plan.methods) {
            if (!bcl::net10::is_field_span(table, method.id)) continue;
            record.wrapper = method.id;
            unsigned verified = 0;
            for (const auto& original : method.checked.sites) {
                if (!bcl::net10::field_span_service(table, method.id, original)) continue;
                ++verified;
                auto bad = original;
                ++bad.il_offset;
                check(!bcl::net10::field_span_service(table, method.id, bad), "replayed service site");
                bad = original;
                bad.roots.clear();
                check(!bcl::net10::field_span_service(table, method.id, bad), "missing root accepted");
                bad = original;
                const U32 root_slot = original.count == 3 ? original.source + 2 : original.source;
                bad.roots.push_back({root_slot, original.binding.parameters.back()});
                check(!bcl::net10::field_span_service(table, method.id, bad), "duplicate root accepted");
                if (original.count == 3) {
                    bad = original;
                    bad.roots.push_back({original.source, original.binding.parameters[0]});
                    check(!bcl::net10::field_span_service(table, method.id, bad), "spurious scalar root accepted");
                }
                bad = original;
                bad.binding.parameters.back().readonly_byref = true;
                check(!bcl::net10::field_span_service(table, method.id, bad), "readonly param accepted");
                bad = original;
                bad.result.readonly_byref = true;
                bad.binding.value.readonly_byref = true;
                check(!bcl::net10::field_span_service(table, method.id, bad), "readonly result accepted");
                bad = original;
                bad.destination = bad.source + 1;
                check(!bcl::net10::field_span_service(table, method.id, bad), "mismatched destination accepted");
                bad = original;
                bad.binding.host_callback = true;
                check(!bcl::net10::field_span_service(table, method.id, bad), "host_callback accepted");
                bad = original;
                bad.binding.writes_last_argument = !bad.binding.writes_last_argument;
                check(!bcl::net10::field_span_service(table, method.id, bad), "writes_last_argument tamper accepted");
            }
            check(verified == 2, "missing field span services");
        }
        check(record.wrapper != 0, "missing CreateSpan frame");
        interp::Execution execution{100000};
        execution.user = &record;
        execution.method_trace = trace;
        runtime::CallStatus status{};
        const auto actual = runtime::invoke_calls(program, state, &arg, 1, execution, {}, &status, &services);
        check(actual == expected && status.stress_collections, "wrong span data under GC stress");
        check(record.initializer_count == (activated ? 0u : 3u), "BitConverter initializer count");
        activated = true;
        constexpr U32 expected_il[]{0, 1, 6, 11, 16, 18, 23, 28, 29, 34};
        check(record.count == calls * std::size(expected_il), "wrong CreateSpan trace length");
        for (U32 i = 0; i < record.count; ++i) {
            check(record.offsets[i] == expected_il[i % std::size(expected_il)], "wrong CreateSpan IL path");
        }
    };
    invoke("Length", 10, 13, 1);
    invoke("Two", -2, 30, 2);
    invoke("Read", -6, 5, 1);
    invoke("ReadLast", 5, 42, 1);
    for (const auto* invalid : {"Escape", "Conflict", "Get", "EscapeReference"}) {
        reject([&] { (void)prepare::plan_managed(table, entry(invalid)); }, Error::Unsupported);
    }
    // UserModReq exercises a verified readonly direct borrow return (TASK-078).
    {
        const auto modreq_plan = prepare::plan_managed(table, entry("UserModReq"));
        const auto modreq_program = runtime::compile_calls(modreq_plan, state);
        interp::Execution execution{10000};
        runtime::CallStatus status{};
        const std::int32_t arg = 42;
        check(runtime::invoke_calls(modreq_program, state, &arg, 1, execution, {}, &status, &services) == 42,
              "UserModReq readonly borrow return mismatch");
    }
    invoke("Read", -6, 5, 1);

    const auto caller = entry("Length");
    const auto token = table.method(caller).definition.token;
    const auto il = user.body(token).il;
    check(il.size >= 5 && il.data[0] == 0xd0 && il.data[4] == 4, "expected field ldtoken");
    const U32 field_token = 0x04000000u | il.data[1] | (U32{il.data[2]} << 8) | (U32{il.data[3]} << 16);
    const auto field = table.bind_field(caller, field_token);
    const auto window = bcl::net10::field_span_data(table, field, table.primitive(8));
    check(window.count == 3 && window.bytes.size == 12, "incorrect field extent");
    vm::CallStack stack(2, 8);
    vm::ManagedValues values(stack, heap.heap());
    const auto address = values.image_data(window.bytes);
    check(!address.owner().address && !address.contains_reference(), "image data treated as managed object");
    const auto first = address.slice(0, 4);
    check(first.load_bits() == 11 && address.advance(8).load_bits() == 37, "incorrect image contents");
    reject([&] { first.store_bits(0); }, Error::Unsupported);
    reject([&] { first.clear(); }, Error::Unsupported);
    reject([&] { (void)address.advance(13); }, Error::BadArgument);
    reject([&] { (void)address.slice(0, 8).load_reference(); }, Error::Unsupported);
    reject([&] { (void)bcl::net10::field_span_data(table, field, table.primitive(0x1c)); }, Error::Unsupported);
    check(first.load_bits() == 11, "write changed immutable field");

    const auto& tables = user.tables();
    U32 row = 0;
    for (U32 i = 1; i <= tables.rows(29); ++i) {
        if (tables.column(0x1d000000 | i, 1) == (field_token & 0xffffff)) row = 0x1d000000 | i;
    }
    check(row != 0, "missing FieldRVA");
    const auto corrupt = [&](U32 pos, std::uint8_t mask, Error code) {
        auto copy = file;
        copy.at(pos) ^= mask;
        reject([&] {
            const metadata::CliImage bad(view(copy));
            const types::BindingScope changed({&bad, &core.image(), &facade.image()}, {&core, &facade});
            types::InstantiationTable fresh(changed);
            (void)prepare::plan_managed(fresh, fresh.entry({0, token}));
        }, code);
    };
    corrupt(tables.file_offset(field_token), 0x20, Error::Unsupported); // No InitOnly.
    corrupt(tables.file_offset(row), 1, Error::Unsupported); // Misaligned.
    corrupt(tables.file_offset(row) + 3, 0x40, Error::BadImage); // Outside the PE.
    invoke("ReadLast", 5, 42, 1);
}
}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 4, "expected CoreLib, Runtime, FieldSpanCases");
        const loader::FrameworkInput core(view(read_file(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput facade(view(read_file(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        test(read_file(argv[3]), core, facade);
        std::puts("RVA span, closed element, lifetime, readonly, original IL and corruptions OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token %08x il %08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "%s\n", failure.what());
    }
    return 1;
}
