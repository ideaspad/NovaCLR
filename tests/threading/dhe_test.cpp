#include "dhe/analyze.h"
#include "gc/heap.h"
#include "threading/coordinator.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <future>
#include <iterator>
#include <string_view>
#include <thread>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::threading;
using namespace std::chrono_literals;
namespace routing = novaclr::vm::routing;

void check(bool ok, const char* stage) {
    if (!ok) {
        std::fprintf(stderr, "thread_dhe failure: %s\n", stage);
        std::exit(1);
    }
}

metadata::Image load(const char* path) {
    std::ifstream input(path, std::ios::binary);
    check(input.good(), "open Rules.dll");
    const std::vector<std::uint8_t> bytes(std::istreambuf_iterator<char>(input), {});
    return metadata::parse_image(bytes.data(), bytes.size());
}

std::uint32_t resolve(const metadata::Image& image, const char* name) {
    const metadata::Method* method = nullptr;
    check(metadata::resolve_method(image, "Rules", name, "i32(i32)", method) == 0, name);
    return method->token;
}

template<class Operation>
void reject(const char* reason, Operation operation) {
    try {
        operation();
    } catch (const routing::Failure& failure) {
        check(std::string_view(reason) == failure.reason, failure.reason);
        return;
    }
    check(false, reason);
}

void run(const metadata::Image& baseline, const metadata::Image& candidate) {
    const auto& package = aot::generated();
    const auto damage = resolve(baseline, "Damage");
    const auto tick = resolve(candidate, "Tick");
    const auto patch = dhe::Analyzer::analyze(package, baseline, candidate, {damage});
    const auto original = dhe::Analyzer::analyze(package, baseline, baseline, {damage});
    const auto base_tick = resolve(baseline, "Tick");
    routing::Session session;
    session.publish(patch, package, candidate, tick);
    const auto handle = session.handle();
    auto reset = [&] { session.publish(original, package, baseline, base_tick); };

    Coordinator group;
    gc::Heap heap;
    const std::int32_t ten = 10;
    Ticket owner = 0;
    check(group.attach(owner) == Status::Ok, "owner attach");
    check(group.enter(owner, Access::Write) == Status::Ok, "owner enter");
    routing::Event events[3]{};
    routing::Observation trace{events, 3};
    const auto result = session.invoke(handle, &ten, 1, trace);
    check(!result.status && result.value == 28 && !trace.incomplete && trace.count == 3,
          "MULTIPLY Tick(10)");
    check(events[0].baseline_token == base_tick &&
          events[1].candidate_token == resolve(candidate, "Damage") && !events[1].baseline_token &&
          events[2].baseline_token == resolve(baseline, "Armor"), "AOT -> IR -> AOT");
    check(group.leave(owner) == Status::Ok, "owner leave");
    reject("publication closed", reset);

    std::promise<Ticket> waiting;
    std::promise<void> collecting;
    std::promise<void> denied;
    std::promise<void> release;
    struct HostError {};
    std::thread worker([&] {
        try {
            ScopedAttachment scope(group);
            const Ticket ticket = scope.ticket();
            check(scope.status() == Status::Ok, "worker attach");
            check(group.enter(ticket, Access::Write) == Status::Ok, "worker enter");
            reject("wrong owner", reset);
            const auto object = heap.allocate(4);
            check(object && heap.write_i32(object, 0, result.value), "write routed result");
            check(group.yield(ticket, {object}) == Status::Ok, "publish unique root");
            waiting.set_value(ticket);
            check(collecting.get_future().wait_for(10s) == std::future_status::ready, "GC start");
            check(group.resume(ticket) == Status::Conflict, "resume during collection");
            check(!group.has_access(ticket, Access::Read), "access during collection");
            denied.set_value();
            check(release.get_future().wait_for(10s) == std::future_status::ready, "drain");
            check(group.resume(ticket) == Status::Ok, "drain continuation");
            std::int32_t value = 0;
            check(heap.read_i32(object, 0, value) && value == 28, "root lost in GC");
            check(group.yield(ticket, {object}) == Status::Ok, "second wait");
            throw HostError{};
        } catch (const HostError&) {
            // The attachment has unwound before the host consumes this error.
        }
    });
    auto ready = waiting.get_future();
    check(ready.wait_for(10s) == std::future_status::ready, "worker waiting");
    const auto ticket = ready.get();
    check(group.collect(5s, [&](const Roots& roots) {
        collecting.set_value();
        check(denied.get_future().wait_for(10s) == std::future_status::ready, "GC conflict");
        return roots.size() == 1 && heap.collect(roots) && heap.alive(roots[0]);
    }) == Status::Ok, "waiting root");
    check(group.enter(owner, Access::Write) == Status::Ok, "owner reentry");
    const auto retry = session.invoke(handle, &ten, 1);
    check(!retry.status && retry.value == 28, "old route changed");
    check(group.leave(owner) == Status::Ok && group.detach(owner) == Status::Ok, "owner exit");
    // The host must keep the session alive until the coordinator is drained.
    auto close = [&] {
        const auto status = group.close();
        if (status == Status::Ok) {
            session.close();
        }
        return status;
    };
    check(close() == Status::Conflict && !handle.expired(), "premature route destruction");
    reject("publication closed", reset);
    release.set_value();
    worker.join();
    const auto exit = group.last_abnormal_exit();
    check(exit.count == 1 && exit.ticket == ticket && exit.state == State::Waiting &&
          exit.unwinding && exit.root_count == 1, "missing worker unwind diagnostic");
    check(group.collect(5s, [&](const Roots& roots) {
        return roots.empty() && heap.collect(roots) && !heap.live_count();
    }) == Status::Ok, "abandoned root retained");
    check(close() == Status::Ok && handle.expired(), "route still live after close");
    reject("stale handle", [&] { session.invoke(handle, &ten, 1); });
    reject("publication closed", reset);
}

}  // namespace

int main(int argc, char** argv) {
    check(argc == 3, "expected BASE and MULTIPLY Rules.dll paths");
    try {
        run(load(argv[1]), load(argv[2]));
        std::puts("TEST-009 DHE Tick(10)=28 frozen, GC conflict, wait unwind roots=1, drain OK");
        return 0;
    } catch (const routing::Failure& error) {
        std::fprintf(stderr, "routing: %s\n", error.reason);
    } catch (const metadata::ParseError& error) {
        std::fprintf(stderr, "metadata: %s\n", error.reason);
    } catch (const ir::Error& error) {
        std::fprintf(stderr, "IR: %s\n", error.reason);
    }
    return 1;
}
