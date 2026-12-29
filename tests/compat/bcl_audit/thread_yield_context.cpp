#include "metadata/image.h"
#include "threading/identity.h"
#include "vm/typed/linked_scalar.h"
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
void reject(F verify) {
    try {
        verify();
    } catch (const novaclr::ir::Error& error) {
        if (error.status == 3) return;
        throw;
    }
    throw std::runtime_error("accepted an inconsistent thread schedule edge");
}

void check_plans(const typed::Plan& yield, const typed::Plan& sleep, const typed::Plan& duration) {
    require(yield.linked_calls.size() == 1 && sleep.linked_calls.size() == 1, "expected Thread wrappers");
    auto first = yield.linked_calls.begin()->second->root();
    auto second = sleep.linked_calls.begin()->second->root();
    const auto verify_yield = [&] { typed::verify_linked(first); };
    const auto verify_sleep = [&] { typed::verify_linked(second); };
    verify_yield();
    verify_sleep();
    auto& enter = first.edges.at(0);
    auto& wait = second.edges.at(13);
    require(enter.kind == typed::LinkedKind::ThreadYield && enter.service &&
            enter.service->name == "YieldInternal" && wait.kind == typed::LinkedKind::ThreadSleep &&
            wait.service && wait.service->name == "SleepInternal", "missing scheduling QCalls");
    const auto original = enter;
    enter.kind = wait.kind;
    reject(verify_yield);
    enter = original;
    enter.service = wait.service;
    reject(verify_yield);
    enter = original;
    enter.signature.result = {};
    reject(verify_yield);
    enter = original;
    first.function.code.at(1).op = 0x17; // ldc.i4.1 in place of ldc.i4.0 before cgt.un
    reject(verify_yield);
    const auto saved = wait;
    wait.service = nullptr;
    reject(verify_sleep);
    wait = saved;
    wait.signature.parameters.clear();
    reject(verify_sleep);
    wait = saved;
    second.function.code.at(1).op = 0x16; // change the managed lower bound
    reject(verify_sleep);

    bool found = false;
    for (const auto& entry : duration.linked_calls) {
        auto wrapper = entry.second->root();
        if (!wrapper.thread_schedule()) continue;
        found = true;
        require(wrapper.time_parameter() && wrapper.edges.at(1).target && wrapper.edges.at(6).target &&
                wrapper.edges.at(6).target->thread_schedule(), "TimeSpan forwarding");
        typed::verify_linked(wrapper);
        wrapper.edges.at(6).target = wrapper.edges.at(1).target;
        reject([&] { typed::verify_linked(wrapper); });
    }
    require(found, "missing duration wrapper");
}

void run(char** argv) {
    const auto app = load(argv[1]);
    const auto runtime = load(argv[2]);
    const auto core = load(argv[3]);
    const auto thread = load(argv[4]);
    typed::ModuleIndex index;
    const auto compile = [&](const char* name) {
        const metadata::Method* method = nullptr;
        require(metadata::resolve_method(app, "Entry", name, "i32(i32)", method) == 0, name);
        return index.compile(app, *method, {&app, &runtime, &core, &thread});
    };
    const auto yield = compile("YieldValue");
    const auto sleep = compile("SleepZero");
    const auto mixed = compile("Mixed");
    const auto duration = compile("Duration");
    const auto blocked = compile("Blocked");
    check_plans(yield, sleep, duration);

    // The Windows scheduler can return either value. Exercise the result,
    // retaining exclusive plan/state access across start and join.
    typed::StaticState state;
    const auto invoke = [&](const typed::Plan& plan, std::int32_t input, std::uint64_t budget = 100000) {
        return typed::execute(plan, &input, 1, budget, 64, &state);
    };
    const auto exercise = [&] {
        const auto id = novaclr::threading::require_thread_id();
        for (std::int32_t x = -8; x < 8; ++x) {
            const auto result = invoke(yield, x);
            require(result == 0 || result == 1, "non-Boolean Thread.Yield result");
            require(invoke(sleep, x) == x && invoke(duration, x) == x, "zero timeout");
        }
        require(invoke(mixed, 91) == 91 && id == novaclr::threading::require_thread_id(),
                "lost current thread during scheduling or collection");
        return id;
    };
    const auto owner = exercise();
    std::exception_ptr failure;
    std::thread other([&] {
        try {
            require(exercise() != owner, "reused live thread identity");
        } catch (...) {
            failure = std::current_exception();
        }
    });
    other.join();
    if (failure) std::rethrow_exception(failure);
    for (const int timeout : {-1, 1}) {
        try {
            invoke(blocked, timeout);
            throw std::runtime_error("accepted blocking wait");
        } catch (const novaclr::ir::Error& error) {
            require(error.status == 5 && error.token == sleep.linked_calls.begin()->second->root().function.method->token &&
                    error.il_offset == 13, "wrong blocking failure boundary");
        }
    }
    try {
        invoke(yield, 0, 1);
        throw std::runtime_error("skipped instruction budget");
    } catch (const novaclr::ir::Error& error) {
        require(error.status == 7, "wrong instruction limit");
    }
    require(exercise() == owner, "owner identity after refusal and worker exit");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 5) return 2;
    try {
        run(argv);
        std::puts("PASS shared Thread scheduling, GC, worker exit, instruction limit and eight verifier refusals");
        return 0;
    } catch (const novaclr::ir::Error& error) {
        std::fprintf(stderr, "status=%d token=%08X IL_%04X %s\n",
                     error.status, error.token, error.il_offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
