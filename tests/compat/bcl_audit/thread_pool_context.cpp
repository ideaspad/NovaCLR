#include "metadata/image.h"
#include "vm/typed/linked_thread_pool.h"
#include "vm/typed/module_index.h"

#include <cstdint>
#include <cstdio>
#include <exception>
#include <fstream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
namespace metadata = novaclr::metadata;
namespace typed = novaclr::vm::typed;

void require(bool condition, const char* label) {
    if (!condition) throw std::runtime_error(label);
}

metadata::Image load(const char* path) {
    std::ifstream file(path, std::ios::ate | std::ios::binary);
    const auto size = static_cast<std::streamoff>(file.tellg());
    require(size > 0 && size <= 64 * 1024 * 1024, "invalid image size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    require(static_cast<bool>(file.read(reinterpret_cast<char*>(bytes.data()), size)), "short image");
    return metadata::parse_image(bytes.data(), bytes.size());
}

template<class F>
void reject(F action, int expected, const char* label) {
    try {
        action();
    } catch (const novaclr::ir::Error& error) {
        if (error.status == expected) return;
        throw;
    }
    throw std::runtime_error(label);
}

void run(char** argv) {
    const auto app = load(argv[1]);
    const auto runtime = load(argv[2]);
    const auto core = load(argv[3]);
    const auto pool = load(argv[4]);
    const auto threading = load(argv[5]);
    typed::ModuleIndex index;
    const auto compile = [&](const char* name) {
        const metadata::Method* method = nullptr;
        require(metadata::resolve_method(app, "Entry", name, "i32(i32)", method) == 0, name);
        return index.compile(app, *method, {&app, &runtime, &core, &pool, &threading});
    };
    auto drain = compile("Drain");
    const auto total = compile("Total");
    const auto orphan = compile("Orphan");
    const auto flow = compile("Flow");
    const auto isolate = compile("Isolate");
    const auto nested = compile("Nested");
    const auto wrap = compile("Wrap");
    const auto fill = compile("Fill");
    const auto order = compile("Order");
    const auto fault = compile("Fault");
    const auto fault_isolated = compile("FaultIsolated");
    typed::StaticState state;
    const auto invoke = [&](const typed::Plan& plan, std::int32_t input,
                            std::uint64_t budget = 1000000, std::uint32_t depth = 64) {
        return typed::execute(plan, &input, 1, budget, depth, &state);
    };
    require(invoke(drain, 17) == 17 && invoke(total, 0) == 17, "missing final worker drain");
    require(invoke(orphan, 17) == 17 && invoke(total, 0) == 20, "lost queued delegate target or state");
    require(invoke(flow, 33) == 33, "captured, unsafe or suppressed context");
    require(invoke(isolate, 41) == 41, "caught callback exception or unsafe null isolation");
    require(invoke(nested, 43) == 43, "nested callback enqueue ordering");
    require(invoke(wrap, 47) == 47 && invoke(total, 0) == 40, "ring buffer wrap-around after drain");
    require(invoke(fill, 32) == 32 && invoke(total, 0) == 32, "segment boundary or lost callbacks");
    reject([&] { invoke(fill, 33); }, 5, "accepted unsupported queue growth");
    reject([&] { invoke(order, 1, 48); }, 7, "ignored instruction budget");
    reject([&] { invoke(order, 1, 100000, 4); }, 7, "ignored call depth");
    reject([&] { invoke(fault, 1); }, 5, "silently discarded callback fault");
    require(invoke(order, -11) == -11, "failure leaked pending work");
    reject([&] { invoke(fault_isolated, 1); }, 5, "caller caught unhandled callback fault");
    require(invoke(total, 0) == 10, "wrong fault isolation boundary");
    require(invoke(order, -13) == -13, "isolated fault leaked pending work");

    // The same verified plan can move to another thread after exclusive handoff.
    std::exception_ptr failure;
    std::thread worker([&] {
        try {
            require(invoke(drain, 27) == 27 && invoke(total, 0) == 27, "foreign worker ownership");
        } catch (...) {
            failure = std::current_exception();
        }
    });
    worker.join();
    if (failure) std::rethrow_exception(failure);
    require(invoke(drain, -15) == -15 && invoke(total, 0) == -15, "worker exit cleanup");

    const typed::Module module(app);
    const auto verify = [&] { typed::verify(module, drain, drain.methods.at(drain.entry)); };
    verify();
    for (auto& candidate : drain.calls) {
        auto& call = candidate.second;
        if (call.builtin != typed::Builtin::LinkedThreadPool) continue;
        const auto original = call;
        call.signature.parameters.at(0) = {typed::Kind::Object};
        reject(verify, 3, "accepted forged callback signature");
        call = original;
        call.builtin = typed::Builtin::None;
        reject(verify, 3, "accepted missing registration marker");
        call = original;
        call.method = 0;
        reject(verify, 3, "accepted missing registration method");
        return;
    }
    throw std::runtime_error("missing thread pool registration call");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 6) return 2;
    try {
        run(argv);
        std::puts("PASS thread pool final drain, GC, segment boundary, faults, isolation, wrap, budgets, thread exit and verifier refusals");
        return 0;
    } catch (const novaclr::ir::Error& error) {
        std::fprintf(stderr, "status=%d token=%08X IL_%04X %s\n",
                     error.status, error.token, error.il_offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
