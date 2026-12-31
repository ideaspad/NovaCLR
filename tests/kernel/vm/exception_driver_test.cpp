#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <novaclr/api.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

extern "C" void check_exception_abi(NCR_Bytes, const NCR_Bytes*, std::uint32_t, std::uint32_t, int);

namespace {

using namespace novaclr;

void check(bool result, const char* reason) {
    if (!result) {
        throw std::runtime_error(reason);
    }
}

std::vector<std::uint8_t> read_image(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    check(size > 0 && size <= UINT32_MAX, "Invalid input size");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
    check(file.good(), "Input read failed");
    return data;
}

Bytes bytes(const std::vector<std::uint8_t>& image) {
    return {image.data(), static_cast<std::uint32_t>(image.size())};
}

void check_dispatch_roots(vm::ManagedHeap& heap, vm::StaticState& state) {
    // Isolate the exception driver as the sole source of roots. A second
    // throw inside a class initializer cannot select the suspended caller.
    vm::CallStack stack(2, 16);
    vm::ManagedValues values(stack, heap.heap());
    vm::ExceptionDriver driver(heap.instances(), heap.layouts(), heap, 4);
    const auto base = heap.instances().core_type("ArithmeticException");
    const vm::ExceptionPlan caller{{{vm::ClauseKind::Catch, 0, 10, 10, 5, base}}};
    const vm::ExceptionPlan cleanup{{{vm::ClauseKind::Finally, 0, 2, 2, 2, 0}}};
    auto collect = [&] {
        std::vector<gc::ObjectRef> roots;
        driver.visit_roots([&](std::uintptr_t address, std::uint64_t generation) {
            roots.push_back({address, generation});
        });
        return heap.collect(state, values, roots.data(), roots.size());
    };

    driver.enter(0, caller, false, 0x06000001, 11);
    const auto first = driver.exception_object("OverflowException");
    const auto caught = driver.raise(first, 4);
    check(caught.step == vm::ExceptionStep::Catch && caught.root == first.address, "Base catch");
    check(collect().objects_marked == 1 && heap.heap().alive(first), "Lost caught exception");
    driver.site(11);
    driver.enter(1, cleanup, true, 0x06000002, 12);
    const auto inner = driver.exception_object("OverflowException");
    check(driver.raise(inner, 1).step == vm::ExceptionStep::Cleanup, "Missing initializer cleanup");
    check(collect().objects_marked == 2 && heap.heap().alive(inner), "Lost nested exception");
    check(driver.end_cleanup().step == vm::ExceptionStep::Pop, "Missing initializer pop");
    check(driver.popped().step == vm::ExceptionStep::Unhandled && driver.unhandled_method() == 12,
          "Initializer escaped into caller");
    check(collect().objects_marked == 1 && !heap.heap().alive(inner), "Retained released exception");
    const auto rethrow = driver.rethrow(12);
    check(rethrow.step == vm::ExceptionStep::Pop && rethrow.root == first.address, "Rethrow identity");
    check(driver.popped().step == vm::ExceptionStep::Unhandled && driver.unhandled_method() == 11 &&
          driver.unhandled().il_offset == 4, "Rethrow lost origin");
    check(!collect().objects_marked && !heap.heap().alive(first), "Retained catch root after exit");

    driver.enter(0, caller);
    driver.site(4);
    driver.enter(1, cleanup, true);
    check(driver.raise(driver.exception_object("OverflowException"), 1).step == vm::ExceptionStep::Cleanup,
          "Skipped initializer finally");
    check(driver.end_cleanup().step == vm::ExceptionStep::Pop &&
          driver.popped().step == vm::ExceptionStep::Unhandled, "Outer handler consumed initializer error");
    driver.abort();
    check(!collect().objects_marked, "Retained root after abort");

    // Keep no stack or static roots to either object. A replacement thrown
    // from a cleanup has its own first pass while the original dispatch
    // remains suspended. Only crossing that cleanup retires its root.
    const vm::ExceptionPlan filtered{{
        {vm::ClauseKind::Filter, 0, 10, 20, 5, 10},
        {vm::ClauseKind::Catch, 0, 10, 25, 5, base}
    }};
    driver.enter(0, filtered, false, 0x06000003, 13);
    driver.site(9);
    driver.enter(1, cleanup, false, 0x06000004, 14);
    const auto original = driver.exception_object("OverflowException");
    check(driver.raise(original, 1).step == vm::ExceptionStep::Filter, "Missing initial filter");
    check(driver.end_filter(true).step == vm::ExceptionStep::Cleanup, "Missing replacement scope");
    check(collect().objects_marked == 1 && heap.heap().alive(original), "Missing cleanup root");
    const auto replacement = driver.exception_object("OverflowException");
    check(driver.raise(replacement, 3).step == vm::ExceptionStep::Filter, "Missing replacement filter");
    check(collect().objects_marked == 2 && heap.heap().alive(original) && heap.heap().alive(replacement),
          "Premature cleanup root release");
    check(driver.end_filter(false).step == vm::ExceptionStep::Pop, "Expected to exit cleanup");
    check(collect().objects_marked == 1 && !heap.heap().alive(original) && heap.heap().alive(replacement),
          "Incorrect root after crossing cleanup");
    const auto selected = driver.popped();
    check(selected.step == vm::ExceptionStep::Catch && selected.il_offset == 25 &&
          selected.root == replacement.address && selected.origin.method == 14 && selected.origin.il_offset == 3,
          "Incorrect replacement catch");
    check(collect().objects_marked == 1 && heap.heap().alive(replacement), "Lost replacement catch root");
    check(driver.rethrow(26).step == vm::ExceptionStep::Pop, "Expected replacement rethrow pop");
    check(driver.popped().step == vm::ExceptionStep::Unhandled &&
          driver.unhandled_method() == 14 && driver.unhandled().il_offset == 3, "Lost replacement origin");
    check(!collect().objects_marked && !heap.heap().alive(replacement), "Retained replacement after exit");
}

using U32 = std::uint32_t;
struct Site {
    U32 method;
    U32 pc;
    U32 il;
};

struct Trace {
    Site sites[256]{};
    std::size_t count = 0;

    static void record(void* context, U32 method, U32 pc, U32 il) noexcept {
        auto& self = *static_cast<Trace*>(context);
        if (self.count < std::size(self.sites)) {
            self.sites[self.count] = {method, pc, il};
        }
        ++self.count;
    }

    std::size_t unique(U32 method, U32 il) const {
        check(count <= std::size(sites), "Trace exceeded fixture capacity");
        auto found = count;
        for (std::size_t i = 0; i < count; ++i) {
            if (sites[i].method == method && sites[i].il == il) {
                check(found == count, "Repeated EH site");
                found = i;
            }
        }
        check(found != count, "Missing EH site");
        return found;
    }

    U32 entry(const runtime::CallProgram& program, const metadata::CliImage& image,
              std::string_view name) const {
        U32 result = 0;
        check(count <= std::size(sites), "Trace exceeded fixture capacity");
        for (std::size_t i = 0; i < count; ++i) {
            const auto site = sites[i];
            const auto& method = program.method(site.method);
            if (site.pc == 0 && method.image == program.entry().image && image.method(method.token).name == name) {
                check(!result, "Repeated method entry");
                result = site.method;
            }
        }
        check(result != 0, "Missing method entry");
        return result;
    }

    void check_unwind(const runtime::CallProgram& program, const metadata::CliImage& image,
                      bool overflow) const {
        const auto owner = program.entry().id;
        const auto touch = entry(program, image, "Touch");
        const auto body = image.body(program.entry().token);
        const auto& filter = body.clauses.at(0);
        const auto& cleanup = body.clauses.at(1);
        check(filter.flags == 1 && cleanup.flags == 2, "Unexpected Unwind regions");
        const auto enter = unique(touch, 0);
        const auto exit = unique(owner, cleanup.handler_offset);
        check(enter < exit, "Cleanup before Touch");
        if (overflow) {
            const auto search = unique(owner, filter.class_token_or_filter_offset);
            const auto handler = unique(owner, filter.handler_offset);
            check(enter < search && search < handler && handler < exit, "Wrong nested handler order");
            std::printf("boundary,Touch=1 entry=%zu filter=%zu catch=%zu finally=%zu\n",
                        enter, search, handler, exit);
        } else {
            std::printf("boundary,Touch=1 entry=%zu finally=%zu\n", enter, exit);
        }
    }

    void check_search(const runtime::CallProgram& program, const metadata::CliImage& image,
                      bool accepted) const {
        const auto owner = program.entry().id;
        const auto below = entry(program, image, "Below");
        const auto inspect = entry(program, image, "Inspect");
        const auto body = image.body(program.entry().token);
        const auto lower = image.body(program.method(below).token);
        const auto& filter = body.clauses.at(0);
        check(filter.flags == 1 && body.clauses.at(1).flags == 0 &&
              lower.clauses.at(0).flags == 2, "Unexpected Search regions");
        const auto enter = unique(below, 0);
        const auto search = unique(owner, filter.class_token_or_filter_offset);
        const auto observer = unique(inspect, 0);
        const auto cleanup = unique(below, lower.clauses.at(0).handler_offset);
        const auto handler = unique(owner, body.clauses.at(accepted ? 0 : 1).handler_offset);
        check(enter < search && search < observer && observer < cleanup && cleanup < handler,
              "Wrong cross-frame search or unwind order");
        std::printf("boundary,Below=%zu filter=%zu Inspect=%zu finally=%zu catch=%zu\n",
                    enter, search, observer, cleanup, handler);
    }
};

// Use a fresh scope per abort. The controlled positive run supplies the exact
// number of charged instructions preceding the protected call / add.ovf.
void check_abort(types::InstantiationTable& table, types::LayoutTable& layouts,
                 const metadata::CliImage& image, U32 entry, Site stop, std::size_t before,
                 Error expected) {
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    const auto program = runtime::compile_calls(prepare::plan_managed(table, entry), state);
    runtime::CallStatus status{};
    Trace trace;
    interp::Execution execution{expected == Error::LimitExceeded ? before : 100000};
    execution.user = &trace;
    execution.method_trace = Trace::record;
    if (expected == Error::InternalError) {
        execution.safepoint_context = &stop;
        execution.safepoint = [](void* context, U32 id, U32 pc, U32 il) {
            const auto& site = *static_cast<const Site*>(context);
            if (id == site.method && pc == site.pc && il == site.il) {
                throw Failure{Error::InternalError, "injected precharge fault"};
            }
        };
    }
    const std::int32_t input = INT32_MAX;
    try {
        (void)runtime::invoke_calls(program, state, &input, 1, execution, {}, &status, &services);
    } catch (const Failure& failure) {
        const auto token = program.method(stop.method).token;
        check(failure.code == expected && failure.token == token && failure.il_offset == stop.il &&
              failure.steps == before && execution.executed == before && trace.count == before,
              "Wrong non-managed abort");
        check(status.faulted && status.wrote_statics && !status.filters && !status.handlers &&
              !status.cleanups, "Non-managed abort entered EH or left writable state live");
        const auto name = image.method(token).name;
        std::printf("boundary,%s %.*s IL=%u steps=%zu faulted=1 filters=0 handlers=0 cleanups=0\n",
                    expected == Error::LimitExceeded ? "budget" : "internal",
                    static_cast<int>(name.size()), name.data(), stop.il, before);
        return;
    }
    check(false, "Non-managed abort returned a result");
}

NCR_Bytes span(Bytes bytes) {
    return {bytes.data, bytes.size};
}

void reject_mutated(const metadata::CliImage& image, U32 token, const NCR_Bytes* framework) {
    const auto body = image.body(token);
    check(body.il.size == 69 && body.il.data[13] == 0xde && body.il.data[41] == 0x26 &&
          body.il.data[0] == 0x16 && body.il.data[1] == 0x80 && body.il.data[7] == 0x28,
          "Unexpected KernelCases.Unwind IL");
    const auto file = image.file();
    std::vector<std::uint8_t> data(file.data, file.data + file.size);
    auto* il = data.data() + body.file_offset;
    il[13] = 0x2b; // br.s out of the protected region instead of leave.s.
    check_exception_abi(span(bytes(data)), framework, token, 13, 1);
    il[13] = 0xde;
    il[41] = 0x0a; // stloc.0 into int32, but handler entry carries the exception.
    check_exception_abi(span(bytes(data)), framework, token, 41, 1);
    il[41] = 0x26;
    il[0] = 0x2b; // Replace reset with br.s into the middle of the try (IL_0007).
    il[1] = 5;
    std::fill(il + 2, il + 6, std::uint8_t{});
    check_exception_abi(span(bytes(data)), framework, token, 0, 1);
}

void run(const char* cases, const char* cross, const std::filesystem::path& framework) {
    const metadata::CliImage original(bytes(read_image(cases)));
    const metadata::CliImage helper(bytes(read_image(cross)));
    using loader::FrameworkInput;
    using loader::FrameworkRole;
    const FrameworkInput core(bytes(read_image(framework / "System.Private.CoreLib.dll")),
                              "win-x64", FrameworkRole::CoreLib);
    const FrameworkInput facade(bytes(read_image(framework / "System.Runtime.dll")),
                                "win-x64", FrameworkRole::Runtime);
    const FrameworkInput collections(bytes(read_image(framework / "System.Collections.dll")),
                                     "win-x64", FrameworkRole::Collections);
    const types::BindingScope scope({&original, &helper, &core.image(), &facade.image(), &collections.image()},
                                    {&core, &facade, &collections});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap, true};
    vm::StaticState state;
    auto compile = [&](std::uint32_t image, const char* type, const char* name) {
        const auto token = scope.image(image).resolve_i32(type, name, "i32(i32)");
        const auto id = table.entry({image, token});
        return runtime::compile_calls(prepare::plan_managed(table, id), state);
    };
    const auto unwind = compile(0, "Nova.Tests.KernelCases", "Unwind");
    const auto search = compile(1, "Nova.Tests.CrossFrame", "Search");
    const auto unhandled = compile(1, "Nova.Tests.CrossFrame", "Unhandled");
    const auto trace = compile(1, "Nova.Tests.CrossFrame", "LastTrace");

    const NCR_Bytes inputs[] = {span(core.image().file()), span(facade.image().file()),
                                span(collections.image().file())};
    runtime::CallStatus status{};
    Trace events;
    auto invoke = [&](const runtime::CallProgram& program, std::int32_t arg) {
        status = {};
        interp::Execution execution{100000};
        events.count = 0;
        execution.method_trace = Trace::record;
        execution.user = &events;
        return runtime::invoke_calls(program, state, &arg, 1, execution, {}, &status, &services);
    };
    auto verify = [&](const char* name, const runtime::CallProgram& program, std::int32_t arg,
                      std::int32_t expected, unsigned filters, unsigned cleanups, unsigned handlers) {
        const auto actual = invoke(program, arg);
        std::printf("%s,%d,filters=%llu,cleanups=%llu,handlers=%llu,collections=%llu,stress=%llu\n",
                    name, actual, status.filters, status.cleanups, status.handlers,
                    status.collection_calls, status.stress_collections);
        check(actual == expected, "Exception result mismatch");
        check(!status.faulted && status.filters == filters && status.cleanups == cleanups &&
              status.handlers == handlers, "Unexpected handler sequence");
    };

    verify("normal", unwind, 1, 13, 0, 1, 0);
    events.check_unwind(unwind, original, false);
    verify("overflow", unwind, INT32_MAX, 51, 1, 1, 1);
    events.check_unwind(unwind, original, true);
    const auto touch = events.entry(unwind, original, "Touch");
    const auto checked = original.body(unwind.method(touch).token).il;
    const auto call = events.unique(unwind.entry().id, 7);
    const auto add = events.unique(touch, checked.size - 2);
    check(checked.data[checked.size - 2] == 0xd6 && call < add, "Missing Touch add.ovf");
    for (auto position : {call, add}) {
        for (auto reason : {Error::LimitExceeded, Error::InternalError}) {
            check_abort(table, layouts, original, unwind.entry().id, events.sites[position], position, reason);
        }
    }
    verify("accepted", search, 1, 1234, 1, 1, 1);
    check(status.collection_calls == 1 && status.stress_collections > 0, "Missing filter collection");
    events.check_search(search, helper, true);
    verify("rejected", search, 0, 1235, 1, 1, 1);
    events.check_search(search, helper, false);
    verify("filter-throw", search, INT32_MAX, 1235, 1, 1, 1);
    events.check_search(search, helper, false);
    bool escaped = false;
    try {
        (void)invoke(unhandled, INT32_MAX);
    } catch (const Failure& failure) {
        if (failure.code != Error::ManagedException) {
            throw;
        }
        escaped = true;
        check(failure.image_index == 1 && failure.token != 0 && helper.method(failure.token).name == "Below",
              "Missing original throw identity");
        const auto il = helper.body(failure.token).il;
        check(failure.il_offset < il.size && il.data[failure.il_offset] == 0xd6 && failure.steps > 0,
              "Unhandled location does not identify the original add.ovf");
        check(!status.faulted && status.cleanups == 1 && !status.handlers, "Invalid unhandled exit");
        check_exception_abi(span(helper.file()), inputs, failure.token, failure.il_offset, 0);
        reject_mutated(original, unwind.entry().token, inputs);
    }
    check(escaped, "Expected unhandled overflow");
    verify("unhandled-cleanup", trace, 0, 13, 0, 0, 0);
    verify("reuse", unhandled, 41, 42, 0, 1, 0);
    check_dispatch_roots(heap, state);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 4, "Expected KernelCases.dll CrossFrame.dll framework-directory");
        run(argv[1], argv[2], argv[3]);
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "Error %d token=%08X IL=%08X steps=%llu: %s\n",
                     static_cast<int>(failure.code), failure.token, failure.il_offset,
                     failure.steps, failure.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
