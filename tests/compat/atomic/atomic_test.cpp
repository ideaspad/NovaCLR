#include "threading/interlocked.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <future>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

namespace {

using novaclr::threading::InterlockedCell;
using namespace std::chrono_literals;

void check(bool ok, const char* stage) {
    if (!ok) {
        std::cerr << "TASK-021 failure " << stage << std::endl;
        std::exit(1);
    }
}

template<class T>
bool execute(std::istringstream& input, const std::string& operation, unsigned width) {
    T initial = 0;
    T operand = 0;
    T comparand = 0;
    std::string extra;
    if (!(input >> initial >> operand >> comparand) || (input >> extra)) {
        return false;
    }
    InterlockedCell<T> cell(initial);
    T returned = 0;
    if (operation == "add") {
        returned = cell.add(operand);
    } else if (operation == "inc") {
        returned = cell.increment();
    } else if (operation == "dec") {
        returned = cell.decrement();
    } else if (operation == "exchange") {
        returned = cell.exchange(operand);
    } else if (operation == "cas") {
        returned = cell.compare_exchange(operand, comparand);
    } else if (operation == "and") {
        returned = cell.bit_and(operand);
    } else if (operation == "or") {
        returned = cell.bit_or(operand);
    } else if (operation == "read") {
        returned = cell.volatile_read();
    } else if (operation == "write") {
        cell.volatile_write(operand);
    } else if (operation == "atomic_read" && width == 64) {
        returned = cell.read();
    } else {
        return false;
    }
    std::cout << width << ' ' << operation << ' ' << initial << ' ' << operand << ' '
              << comparand << ' ' << returned << ' ' << cell.volatile_read() << '\n';
    return true;
}

int vectors() {
    std::string line;
    bool any = false;
    while (std::getline(std::cin, line)) {
        std::istringstream input(line);
        unsigned width = 0;
        std::string operation;
        if (!(input >> width >> operation) ||
            !((width == 32 && execute<std::int32_t>(input, operation, width)) ||
              (width == 64 && execute<std::int64_t>(input, operation, width)))) {
            return 2;
        }
        any = true;
    }
    return any && std::cin.eof() ? 0 : 2;
}

template<class T>
void concurrent_operations() {
    constexpr unsigned count = 4;
    constexpr unsigned repetitions = 8192;
    InterlockedCell<T> winner;
    InterlockedCell<T> total;
    InterlockedCell<T> mask;
    InterlockedCell<T> cleared(15);
    std::array<T, count> observed{};
    std::array<std::thread, count> threads;
    std::array<std::promise<void>, count> ready;
    std::promise<void> release;
    auto start = release.get_future().share();
    std::vector<T> values(count * repetitions);
    for (unsigned i = 0; i < count; ++i) {
        threads[i] = std::thread([&, i] {
            ready[i].set_value();
            check(start.wait_for(10s) == std::future_status::ready, "worker start");
            observed[i] = winner.compare_exchange(static_cast<T>(i + 1), 0);
            const T bit = static_cast<T>(std::make_unsigned_t<T>{1} << i);
            check((mask.bit_or(bit) & bit) == 0, "OR old value");
            check((cleared.bit_and(static_cast<T>(~bit)) & bit) != 0, "AND old value");
            for (unsigned j = 0; j < repetitions; ++j) {
                values[i * repetitions + j] = total.increment();
            }
        });
    }
    for (auto& signal : ready) {
        check(signal.get_future().wait_for(10s) == std::future_status::ready, "ready");
    }
    release.set_value();
    for (auto& worker : threads) {
        worker.join();
    }
    const T selected = winner.read();
    check(selected >= 1 && selected <= 4, "winner range");
    for (unsigned i = 0; i < count; ++i) {
        check(observed[i] == (selected == static_cast<T>(i + 1) ? 0 : selected), "one winner");
    }
    check(mask.read() == 15 && cleared.read() == 0, "bit masks");
    std::sort(values.begin(), values.end());
    check(total.read() == static_cast<T>(values.size()), "final increment count");
    for (std::size_t i = 0; i < values.size(); ++i) {
        check(values[i] == static_cast<T>(i + 1), "unique increments");
    }
}

template<class T>
void publication() {
    constexpr T rounds = 4096;
    constexpr T high = (std::numeric_limits<T>::max)();
    constexpr T low = (std::numeric_limits<T>::min)();
    InterlockedCell<T> published;
    InterlockedCell<T> consumed;
    std::atomic<T> payload{0};
    const auto deadline = std::chrono::steady_clock::now() + 15s;
    auto await = [&](const InterlockedCell<T>& flag, T target) {
        while (flag.volatile_read() != target) {
            check(std::chrono::steady_clock::now() < deadline, "publication timeout");
            std::this_thread::yield();
        }
    };
    // Only the two volatile flags establish happens-before. The payload
    // stays atomic so a broken implementation cannot cause a data race.
    std::thread producer([&] {
        for (T i = 1; i <= rounds; ++i) {
            await(consumed, static_cast<T>(i - 1));
            payload.store(i % 2 ? high : low, std::memory_order_relaxed);
            published.volatile_write(i);
        }
    });
    for (T i = 1; i <= rounds; ++i) {
        await(published, i);
        check(payload.load(std::memory_order_relaxed) == (i % 2 ? high : low), "read payload");
        consumed.volatile_write(i);
    }
    producer.join();
}

template<class T>
void run_tests() {
    constexpr T high = (std::numeric_limits<T>::max)();
    constexpr T low = (std::numeric_limits<T>::min)();
    InterlockedCell<T> cell(high);
    check(cell.increment() == low && cell.decrement() == high, "wrap endpoints");
    check(cell.exchange(low) == high && cell.add(low) == 0, "wrap double minimum");
    check(cell.compare_exchange(-1, low) == 0 && cell.read() == 0, "CAS failure");
    check(cell.compare_exchange(-1, 0) == 0 && cell.read() == -1, "CAS success");
    concurrent_operations<T>();
    publication<T>();
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--vectors") {
        return vectors();
    }
    if (argc != 1) {
        return 2;
    }
    run_tests<std::int32_t>();
    run_tests<std::int64_t>();
    std::cout << "TASK-021 i32/i64 each 4x8192 increments, CAS, masks, 4096 publications OK\n";
}
