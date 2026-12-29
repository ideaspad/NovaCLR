// BM-502 native diagnostic. Run seven separate processes with round 1..7.
#include "gc/heap.h"
#include "threading/coordinator.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <future>
#include <iostream>
#include <random>
#include <string_view>
#include <thread>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace {

using namespace novaclr::threading;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using Count = std::uint64_t;
constexpr unsigned batch_size = 64;
constexpr unsigned max_workers = 4;

enum class Work { Private, Read, Write, Allocate };

void check(bool condition, const char* stage) {
    if (!condition) {
        std::cerr << "BM-502 failed: " << stage << std::endl;
        std::exit(1);
    }
}

Count elapsed_ns(Clock::time_point from) {
    return static_cast<Count>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - from).count());
}

Count cpu_ns() {
#ifdef _WIN32
    FILETIME created{}, exited{}, kernel{}, user{};
    check(GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user) != 0, "CPU");
    const auto ticks = [](FILETIME time) {
        return (static_cast<Count>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
    };
    return (ticks(kernel) + ticks(user)) * 100;
#else
    const auto value = std::clock();
    check(value != static_cast<std::clock_t>(-1), "CPU");
    return static_cast<Count>(static_cast<double>(value) * 1e9 / CLOCKS_PER_SEC);
#endif
}

struct Worker {
    std::promise<void> ready;
    std::promise<void> stopped;
    Count sum = 0;
    Count wait_ns = 0;
};

void run(unsigned round, Work work, unsigned count, bool short_run) {
    // The original 65,536-op probe was below Windows process CPU resolution.
    // Keep that shape replayable. Bound peak memory for the allocation case.
    const unsigned operations = short_run ? 65536u :
        (work == Work::Allocate ? 524288u : 33554432u);
    Coordinator group;
    novaclr::gc::Heap heap;
    Roots live;
    for (unsigned i = 0; i < count; ++i) {
        const auto ref = heap.allocate(4);
        check(ref && heap.write_i32(ref, 0, static_cast<int>(i + 1)), "unique root");
        live.push_back(ref);
    }

    std::array<unsigned, 256> table{};
    for (unsigned i = 0; i < table.size(); ++i) {
        table[i] = i ^ 37;
    }
    std::promise<void> start;
    std::promise<void> release;
    const auto begin = start.get_future().share();
    const auto resume = release.get_future().share();
    std::array<Worker, max_workers> workers;
    std::vector<std::thread> threads;
    Count shared = 0;
    const unsigned per_worker = operations / count;
    const Access mode = work == Work::Private || work == Work::Read ? Access::Read : Access::Write;
    for (unsigned i = 0; i < count; ++i) {
        threads.emplace_back([&, i] {
            auto& result = workers[i];
            const Roots root{live[i]};
            Ticket ticket = 0;
            check(group.attach(ticket) == Status::Ok, "attach");
            result.ready.set_value();
            check(begin.wait_for(30s) == std::future_status::ready, "start");
            for (unsigned offset = 0; offset < per_worker; offset += batch_size) {
                const auto waiting = Clock::now();
                for (;;) {
                    const Status status = offset == 0 ? group.enter(ticket, mode) : group.resume(ticket);
                    if (status == Status::Ok) {
                        break;
                    }
                    check(status == Status::Conflict && Clock::now() - waiting < 30s, "acquire");
                    std::this_thread::yield();
                }
                result.wait_ns += elapsed_ns(waiting);
                for (unsigned j = 0; j < batch_size; ++j) {
                    const unsigned index = (i * per_worker + offset + j) & 255u;
                    const unsigned value = index ^ 37;
                    switch (work) {
                    case Work::Private:
                        result.sum += value;
                        break;
                    case Work::Read:
                        result.sum += table[index];
                        break;
                    case Work::Write:
                        shared += value;
                        break;
                    case Work::Allocate:
                        check(heap.allocate(4) != 0, "allocate");
                        ++result.sum;
                        break;
                    }
                }
                if (offset + batch_size != per_worker) {
                    check(group.yield(ticket, root) == Status::Ok, "yield");
                }
                if (offset + batch_size == per_worker / 2) {
                    result.stopped.set_value();
                    check(resume.wait_for(30s) == std::future_status::ready, "resume");
                }
            }
            check(group.leave(ticket) == Status::Ok, "leave");
            check(group.detach(ticket) == Status::Ok, "detach");
        });
    }
    for (unsigned i = 0; i < count; ++i) {
        check(workers[i].ready.get_future().wait_for(30s) == std::future_status::ready, "ready");
    }
    const auto cpu_start = cpu_ns();
    const auto wall = Clock::now();
    start.set_value();
    for (unsigned i = 0; i < count; ++i) {
        check(workers[i].stopped.get_future().wait_for(30s) == std::future_status::ready, "stop");
    }
    // Every worker is now waiting without a grant. Measure only this known
    // all-stopped interval, excluding the rendezvous and the wakeup latency.
    const auto stationary = Clock::now();
    check(group.collect(5s, [&](const Roots& roots) {
        if (roots.size() != count || !heap.collect(roots) || heap.live_count() != count) {
            return false;
        }
        for (unsigned i = 0; i < count; ++i) {
            std::int32_t value = 0;
            if (!heap.read_i32(live[i], 0, value) || value != static_cast<int>(i + 1)) {
                return false;
            }
        }
        return true;
    }) == Status::Ok, "root survival");
    const auto stopped_ns = elapsed_ns(stationary);
    release.set_value();
    for (auto& thread : threads) {
        thread.join();
    }
    const auto wall_ns = elapsed_ns(wall);
    const auto cpu = cpu_ns() - cpu_start;
    Count sum = shared;
    Count wait = 0;
    for (const auto& result : workers) {
        sum += result.sum;
        wait += result.wait_ns;
    }
    check(sum == (work == Work::Allocate ? operations : Count{operations} * 255 / 2), "checksum");
    check(group.collect(1s, [&](const Roots& roots) {
        return roots.empty() && heap.collect(roots) && heap.live_count() == 0;
    }) == Status::Ok, "release");
    check(group.close() == Status::Ok, "close");
    const char* names[] = {"private", "read", "write", "allocate"};
    std::cout << round << ',' << names[static_cast<unsigned>(work)] << ',' << count << ','
              << operations << ',' << sum << ',' << wall_ns << ',' << wait << ','
              << stopped_ns << ',' << cpu << std::endl;
}

}  // namespace

int main(int argc, char** argv) {
    const bool short_run = argc == 3 && std::string_view(argv[2]) == "--short";
    if ((argc != 2 && !short_run) || argv[1][0] < '1' || argv[1][0] > '7' || argv[1][1] != '\0') {
        std::cerr << "usage: novaclr_thread_bench <round 1..7> [--short]\n";
        return 2;
    }
    const auto round = static_cast<unsigned>(argv[1][0] - '0');
    std::array<unsigned, 12> order{};
    for (unsigned i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    std::mt19937 random(37 + round);
    std::shuffle(order.begin(), order.end(), random);
    for (const auto index : order) {
        run(round, static_cast<Work>(index / 3), 1u << (index % 3), short_run);
    }
}
