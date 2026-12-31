#include "bcl/net10/core_bootstrap.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "metadata/string_literal.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_access.h"
#include "vm/managed_heap.h"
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

struct Trace {
    types::MethodId getter = 0;
    unsigned count = 0;
    U32 offsets[16]{};
};

void trace(void* data, U32 method, U32, U32 il) noexcept {
    auto& record = *static_cast<Trace*>(data);
    if (method == record.getter) {
        if (record.count < 16) record.offsets[record.count] = il;
        ++record.count;
    }
}

void test(const metadata::CliImage& user, const loader::FrameworkInput& core,
          const loader::FrameworkInput& runtime_input) {
    const types::BindingScope scope({&user, &core.image(), &runtime_input.image()}, {&core, &runtime_input});
    types::InstantiationTable table(scope);
    const bcl::CoreBootstrap bootstrap(table);
    const auto string = bootstrap.type(bcl::CoreType::String);
    const auto fields = table.instance_fields(string);
    check(fields.size() == 2 &&
          bootstrap.string_field(table, fields[0]) == bcl::StringField::Length &&
          bootstrap.string_field(table, fields[1]) == bcl::StringField::FirstChar &&
          bootstrap.string_field(table, bootstrap.empty_string_field()) == bcl::StringField::None,
          "invalid string field authorization");
    const auto string_token = table.type(string).definition.token;
    const auto& tables = core.image().tables();
    // In the locked CoreLib, this #US record ends with U+0027 and flag 0.
    // Verify the actual bytes and the length-based read on the authenticated
    // image. An invalid flag must still fail, even in the framework parser.
    const auto file = core.image().file();
    const auto text = tables.user_string(0x2296);
    constexpr U32 origin = 13279826;
    check(file.size >= origin + 118 && file.data[origin] == 0x75 &&
          text.data == file.data + origin + 1 && text.size == 116 &&
          text.data[114] == 0x27 && text.data[115] == 0 && file.data[origin + 117] == 0,
          "unexpected CoreLib user string");
    {
        Buffer malformed(file.data, file.data + file.size);
        malformed[origin + 117] = 2;
        const metadata::CliImage parsed(view(malformed), metadata::PeMode::FrameworkIL);
        try {
            (void)parsed.tables().user_string(0x2296);
            throw std::runtime_error("invalid framework user string flag accepted");
        } catch (const Failure& failure) {
            if (failure.code != Error::BadImage || failure.file_offset != origin) throw;
        }
    }
    types::MethodId index_getter = 0;
    for (U32 i = tables.column(string_token, 5); i < tables.column(string_token + 1, 5); ++i) {
        const auto method = core.image().method(0x06000000 | i);
        if (method.name == "get_Chars") index_getter = table.declared_method(string, method.token);
    }
    check(index_getter && bootstrap.is_string_index(table, index_getter, fields[1], 15) &&
          !bootstrap.is_string_index(table, index_getter, fields[0], 15) &&
          !bootstrap.is_string_index(table, index_getter, fields[1], 16) &&
          !bootstrap.is_string_index(table, bootstrap.object_constructor(), fields[1], 15),
          "string use-site proof");
    const auto user_definition = scope.find_type(0, "Nova.Tests", "UserFields");
    const auto fake = table.bind_type_in(table.module_type(0), user_definition.token);
    const auto user_fields = table.instance_fields(fake);
    check(user_fields.size() == 2, "invalid user fixture");
    for (auto id : user_fields) {
        check(bootstrap.string_field(table, id) == bcl::StringField::None, "granted a user field");
    }

    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    vm::StaticState state;
    const auto entry = table.entry({0, user.resolve_i32("Nova.Tests.StringCases", "Length", "i32(i32)")});
    const auto plan = prepare::plan_managed(table, entry);
    U32 literal = 0;
    Trace record;
    for (const auto& method : plan.methods) {
        if (method.owner == string && method.definition.image == 1 &&
            core.image().method(method.definition.token).name == "get_Length") {
            record.getter = method.id;
        }
        if (method.id != entry) continue;
        for (const auto& site : method.checked.sites) {
            if (site.op == ir::ManagedOp::LoadString && metadata::string_literal(user, site.binding.symbol).size) {
                literal = site.binding.symbol;
            }
        }
    }
    check(literal && record.getter, "missing original string getter or literal");
    const auto program = runtime::compile_calls(plan, state);
    runtime::ManagedServices services{table, layouts, heap, true};
    for (std::int32_t arg : {1, 0, -1}) {
        interp::Execution execution{100000};
        record.count = 0;
        execution.user = &record;
        execution.method_trace = trace;
        runtime::CallStatus status{};
        const auto length = runtime::invoke_calls(program, state, &arg, 1, execution, {}, &status, &services);
        check(length == (arg ? 7 : 0) && status.collection_calls == 1 && status.stress_collections,
              "length or collection mismatch");
        check(record.count == 3 && record.offsets[0] == 0 && record.offsets[1] == 1 && record.offsets[2] == 6,
              "original ldarg.0, ldfld, ret did not execute");
    }

    // A known in-range index can eliminate the unsupported throwing path.
    // Repeat after conflicting calls to catch leaked proof or failure caches.
    const auto lookup = [&](const char* name) {
        return table.entry({0, user.resolve_i32("Nova.Tests.StringCases", name, "i32(i32)")});
    };
    const auto character = [&](const char* name, std::int32_t expected_unit) {
        const auto chars = prepare::plan_managed(table, lookup(name));
        const auto compiled = runtime::compile_calls(chars, state);
        Trace calls{index_getter};
        interp::Execution execution{100000};
        execution.user = &calls;
        execution.method_trace = trace;
        runtime::CallStatus status{};
        const std::int32_t value = 1;
        const auto result = runtime::invoke_calls(compiled, state, &value, 1, execution, {}, &status, &services);
        check(result == expected_unit && status.stress_collections, "wrong UTF-16 index result");
        constexpr U32 offsets[]{0, 1, 2, 7, 14, 15, 20, 21, 22, 27, 28};
        check(calls.count == std::size(offsets), "getter omitted or unexpected branch");
        for (U32 i = 0; i < calls.count; ++i) {
            check(calls.offsets[i] == offsets[i], "wrong get_Chars IL path");
        }
    };
    character("First", 0x732b);
    character("Embedded", 0);
    character("Last", 0xd800);
    for (const auto* name : {"Past", "Negative", "TwoSources", "Character"}) {
        const auto target = lookup(name);
        try {
            (void)prepare::plan_managed(table, target);
        } catch (const Failure& failure) {
            if (failure.code != Error::Unsupported || failure.steps) throw;
            continue;
        }
        throw std::runtime_error("unproven string bounds accepted without the exception closure");
    }
    character("First", 0x732b);

    const auto object = heap.literal(0, literal);
    const auto first = vm::ManagedAccess::string_field(heap.heap(), object, layouts.field_offset(fields[1]), 2);
    check(first.load_bits() == 0x732b, "wrong UTF-16 prefix");
    const auto data = heap.heap().data(object);
    constexpr U32 expected[]{0x732b, 0, 0x00e9, 0x0041, 0xd83d, 0xdc0d, 0xd800, 0};
    check(data.size == 20, "wrong string payload size");
    for (U32 i = 0; i < 8; ++i) {
        check((data.data[4 + 2 * i] | (U32{data.data[5 + 2 * i]} << 8)) == expected[i],
              "lost UTF-16 code unit");
    }
    try {
        first.store_bits(0);
    } catch (const Failure& failure) {
        if (failure.code != Error::Unsupported) throw;
        check(first.load_bits() == 0x732b, "failed write had side effects");
        return;
    }
    throw std::runtime_error("writable string prefix");
}
}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 4, "expected CoreLib, Runtime, StringCases");
        const loader::FrameworkInput core(view(read_file(argv[1])), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput facade(view(read_file(argv[2])), "win-x64", loader::FrameworkRole::Runtime);
        const metadata::CliImage user(view(read_file(argv[3])));
        test(user, core, facade);
        std::puts("String IL: get_Length, bounded get_Chars, UTF-16, GC and read-only prefix OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token %08x il %08x\n", failure.reason, failure.token, failure.il_offset);
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "%s\n", failure.what());
    }
    return 1;
}
