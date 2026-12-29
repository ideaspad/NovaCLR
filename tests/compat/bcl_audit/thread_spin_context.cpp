#include "metadata/image.h"
#include "threading/identity.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"

#include <cstdint>
#include <cstdio>
#include <exception>
#include <fstream>
#include <limits>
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

void check_plans(const typed::Plan& plan) {
    require(plan.linked_calls.size() == 1, "expected one SpinWait wrapper");
    auto outer = plan.linked_calls.begin()->second->root();
    require(outer.edges.size() == 2 && outer.edges.at(16).target, "SpinWait branch");
    auto inner = *outer.edges.at(16).target;
    auto& fast = outer.edges.at(9);
    auto& slow = inner.edges.at(1);
    require(fast.kind == typed::LinkedKind::ThreadSpin && slow.kind == fast.kind &&
            fast.service && fast.service->name == "SpinWaitInternal" &&
            slow.service && slow.service->name == "LongSpinWaitInternal" &&
            outer.function.method->name == "SpinWait" && inner.function.method->name == "LongSpinWait",
            "wrong SpinWait target");
    const auto public_body = [&] { typed::verify_linked(outer); };
    const auto private_body = [&] { typed::verify_linked(inner); };
    public_body();
    private_body();
    const auto first = fast;
    const auto second = slow;
    fast.service = slow.service;
    reject(public_body);
    fast = first;
    slow.service = fast.service;
    reject(private_body);
    slow = second;
    fast.kind = typed::LinkedKind::ThreadSleep;
    reject(public_body);
    fast = first;
    slow.signature.parameters.clear();
    reject(private_body);
    slow = second;
    outer.edges.at(16).target = nullptr;
    reject(public_body);
    outer.edges.at(16).target = &inner;
    public_body();
    ++outer.function.code.at(1).operand; // Change the original short/long cutoff.
    reject(public_body);
    inner.function.code.at(1).operand = first.service->token;
    reject(private_body);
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
    const auto spin = compile("Direct");
    const auto mixed = compile("Mixed");
    const auto timer = compile("Timer");
    const auto timer_gc = compile("TimerGc");
    const auto canceled = compile("Canceled");
    check_plans(spin);
    typed::StaticState state;
    const auto invoke = [&](const typed::Plan& plan, std::int32_t x,
                            std::uint64_t budget = 100000, std::uint32_t depth = 64) {
        return typed::execute(plan, &x, 1, budget, depth, &state);
    };
    const auto limit = [&](std::int32_t x, std::uint64_t budget, std::uint32_t depth,
                           std::uint32_t token = 0, std::uint32_t il = 0) {
        try {
            invoke(spin, x, budget, depth);
        } catch (const novaclr::ir::Error& error) {
            require(error.status == 7 && (!token || (error.token == token && error.il_offset == il)),
                    "incorrect spin budget boundary");
            return;
        }
        throw std::runtime_error("unbounded spin request or depth");
    };
    // Direct executes four caller IL operations plus six for SpinWait.
    // Only the private long wrapper adds another three operations.
    for (const int x : {std::numeric_limits<int>::min(), -1, 0, 1, 255, 256, 257, 1023, 1024, 1025, 8192}) {
        const std::uint64_t cost = (x > 0 ? x : 0) + (x >= 1024 ? 13 : 10);
        require(invoke(spin, x, cost) == x, "overcharged spin");
        limit(x, cost - 1, 64);
    }
    const auto& outer = spin.linked_calls.begin()->second->root();
    const auto token = outer.edges.at(16).target->function.method->token;
    limit(1023, 100, 64, outer.function.method->token, 9);
    limit(1024, 100, 64, token, 1);
    limit(std::numeric_limits<int>::max(), std::numeric_limits<std::uint64_t>::max(), 64, token, 1);
    require(invoke(spin, 1023, 2000, 2) == 1023, "short frame depth");
    limit(1024, 2000, 2);
    require(invoke(spin, 1024, 2000, 3) == 1024, "long frame depth");

    const auto exercise = [&] {
        const auto id = novaclr::threading::require_thread_id();
        require(invoke(timer_gc, 0) == 0 && static_cast<std::uint32_t>(invoke(timer_gc, 1025)) == id,
                "lost callback target or thread during nested spin and GC");
        require(invoke(timer, 1) == 1, "due cancellation not polled");
        require(invoke(timer, 0) == 0, "empty spin unexpectedly pumped timers");
        require(invoke(timer, -1) == 0, "revoked timer fired");
        require(invoke(canceled, 91) == 91, "cancellation consumed during spin");
        require(invoke(mixed, 73) == 73 && id == novaclr::threading::require_thread_id(),
                "changed thread during spin or collection");
        return id;
    };
    const auto owner = exercise();
    std::exception_ptr failure;
    std::thread other([&] {
        try {
            require(exercise() != owner, "worker identity");
        } catch (...) {
            failure = std::current_exception();
        }
    });
    other.join();
    if (failure) std::rethrow_exception(failure);
    require(exercise() == owner, "owner identity after worker exit");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 5) return 2;
    try {
        run(argv);
        std::puts("PASS SpinWait budgets, depth, cancellation, nested GC, worker exit and seven verifier refusals");
        return 0;
    } catch (const novaclr::ir::Error& error) {
        std::fprintf(stderr, "status=%d token=%08X IL_%04X %s\n",
                     error.status, error.token, error.il_offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
